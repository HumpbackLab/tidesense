// SPDX-License-Identifier: GPL-3.0-or-later
#include "depth_ros.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#include <sys/resource.h>
#include <rcl/rcl.h>
#include <rcl/error_handling.h>
#include <rclc/rclc.h>
#include <std_msgs/msg/bool.h>
#include <sensor_msgs/msg/image.h>
#include <geometry_msgs/msg/pose_stamped.h>
#include <sensor_msgs/msg/camera_info.h>
#include <rosidl_runtime_c/string_functions.h>
#include <rosidl_runtime_c/primitives_sequence_functions.h>

namespace {
std::string env(const char* key, const char* fallback) {
  auto s = std::getenv(key); return s ? s : fallback;
}
unsigned number(const char* key, unsigned fallback, unsigned min, unsigned max) {
  auto s = env(key,std::to_string(fallback).c_str());
  if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
    throw std::runtime_error(std::string("Invalid ")+key);
  auto n = std::stoull(s);
  if (n < min || n > max) throw std::runtime_error(std::string("Out of range: ")+key);
  return unsigned(n);
}
void check(rcl_ret_t result, const char* what) {
  if (result != RCL_RET_OK) throw std::runtime_error(std::string(what)+": "+rcl_get_error_string().str);
}
void discard(rcl_ret_t result) { if (result != RCL_RET_OK) rcl_reset_error(); }
}

struct DepthRos::Impl {
  const DepthIntrinsics info;
  const bool joint;
  const unsigned domain;
  std::vector<uint8_t> latest;
  std::unique_ptr<NearDepth> near_depth;
  NearPair latest_pair;
  uint64_t poses=0;
  uint64_t stamp = 0, published = 0, connections = 0;
  std::atomic<uint64_t> dropped{0};
  std::atomic<bool> stop{false};
  bool pending=false,pose_pending=false;
  VisualPose pending_pose;
  uint64_t pose_stamp=0;
  std::mutex mutex;
  std::condition_variable wake;
  std::thread worker;

  Impl(const DepthIntrinsics& i,const StereoDepth* stereo,bool is_joint) : info(i), joint(is_joint),
      domain(number("ROS_DOMAIN_ID",0,0,232)), latest(size_t(i.width)*i.height*2),
      near_depth(stereo ? new NearDepth(*stereo) : nullptr),
      worker(&Impl::run,this) {}
  ~Impl() {
    { std::lock_guard<std::mutex> lock(mutex); stop=true; }
    wake.notify_all(); worker.join();
    std::cerr << "depth native-DDS: connections=" << connections << " published=" << published
              << " poses=" << poses << " overwritten_or_busy=" << dropped.load() << '\n';
  }
  bool submitPose(uint64_t t,const VisualPose& pose) {
    if (!joint || t/1000000000ULL>INT32_MAX) throw std::runtime_error("Invalid pose submission");
    std::lock_guard<std::mutex> lock(mutex);
    if (pose_pending) ++dropped;
    pending_pose=pose;
    pose_stamp=t;
    pose_pending=true;
    wake.notify_one();
    return true;
  }
  bool submit(uint64_t t, const cv::Mat& depth,const VisualPose& pose,const NearPair& pair) {
    if (t/1000000000ULL > INT32_MAX || depth.type() != CV_16UC1 ||
        depth.cols != info.width || depth.rows != info.height || !depth.isContinuous())
      throw std::runtime_error("Invalid ROS depth image or timestamp");
    std::unique_lock<std::mutex> lock(mutex,std::try_to_lock);
    if (!lock.owns_lock()) { ++dropped; return false; }
    if (pending) ++dropped;
    std::memcpy(latest.data(),depth.data,latest.size());
    if (near_depth) {
      pose_pending=true;
      pending_pose=pose;
      pose_stamp=t;
    }
    latest_pair=pair;
    stamp = t; pending = true;
    lock.unlock(); wake.notify_one(); return true;
  }
  void session(rcl_init_options_t& options) {
    rclc_support_t support{};
    auto node = rcl_get_zero_initialized_node();
    auto image_pub = rcl_get_zero_initialized_publisher();
    auto tracking_pub = rcl_get_zero_initialized_publisher();
    std_msgs__msg__Bool tracking{};
    auto pose_pub = rcl_get_zero_initialized_publisher();
    auto info_pub = rcl_get_zero_initialized_publisher();
    geometry_msgs__msg__PoseStamped pose{};
    sensor_msgs__msg__Image image{};
    sensor_msgs__msg__CameraInfo camera{};
    bool support_ok=false, node_ok=false, image_pub_ok=false, info_pub_ok=false;
    bool pose_pub_ok=false,pose_ok=false,tracking_ok=false;
    bool image_ok=false, camera_ok=false;
    auto cleanup = [&] {
      if (tracking_ok) discard(rcl_publisher_fini(&tracking_pub,&node));
      if (pose_pub_ok) discard(rcl_publisher_fini(&pose_pub,&node));
      if (info_pub_ok) discard(rcl_publisher_fini(&info_pub,&node));
      if (image_pub_ok) discard(rcl_publisher_fini(&image_pub,&node));
      if (node_ok) discard(rcl_node_fini(&node));
      if (support_ok) discard(rclc_support_fini(&support));
      if (pose_ok) geometry_msgs__msg__PoseStamped__fini(&pose);
      if (camera_ok) sensor_msgs__msg__CameraInfo__fini(&camera);
      if (image_ok) sensor_msgs__msg__Image__fini(&image);
    };
    try {
      auto allocator = rcl_get_default_allocator();
      auto result = rclc_support_init_with_options(&support,0,nullptr,&options,&allocator);
      support_ok = rcl_context_is_valid(&support.context);
      check(result,"support init");
      auto opts=rcl_node_get_default_options();
      opts.enable_rosout=false;
      check(rclc_node_init_with_options(&node,joint?"tidesense_vio_depth":"tidesense_depth",
                                        "/tidesense",&support,&opts),"node init");
      node_ok=true;
      // Reliable depth and CameraInfo retain existing subscriber compatibility.
      // Limit history to one sample and keep all network work off acquisition.
      auto qos = rmw_qos_profile_default; qos.depth = 1;
      check(rclc_publisher_init(&image_pub,&node,
        ROSIDL_GET_MSG_TYPE_SUPPORT(sensor_msgs,msg,Image),"depth/image_raw",&qos),"image publisher");
      image_pub_ok = true;
      check(rclc_publisher_init(&info_pub,&node,
        ROSIDL_GET_MSG_TYPE_SUPPORT(sensor_msgs,msg,CameraInfo),"depth/camera_info",&qos),"CameraInfo publisher");
      info_pub_ok = true;
      if (joint) {
        check(rclc_publisher_init(&pose_pub,&node,
          ROSIDL_GET_MSG_TYPE_SUPPORT(geometry_msgs,msg,PoseStamped),"pose",&qos),"pose publisher");
        pose_pub_ok=true;
        check(rclc_publisher_init_best_effort(&tracking_pub,&node,
          ROSIDL_GET_MSG_TYPE_SUPPORT(std_msgs,msg,Bool),"tracking"),"tracking publisher");
        tracking_ok=true;
        if (!geometry_msgs__msg__PoseStamped__init(&pose)) throw std::runtime_error("pose init");
        pose_ok=true;
        if (!rosidl_runtime_c__String__assign(&pose.header.frame_id,"odom"))
          throw std::runtime_error("pose frame allocation");
      }
      if (!sensor_msgs__msg__Image__init(&image)) throw std::runtime_error("image init");
      image_ok = true;
      if (!sensor_msgs__msg__CameraInfo__init(&camera)) throw std::runtime_error("CameraInfo init");
      camera_ok = true;
      if (!rosidl_runtime_c__String__assign(&image.header.frame_id,"depth_optical_frame") ||
          !rosidl_runtime_c__String__assign(&camera.header.frame_id,"depth_optical_frame") ||
          !rosidl_runtime_c__String__assign(&image.encoding,"16UC1") ||
          !rosidl_runtime_c__String__assign(&camera.distortion_model,"plumb_bob") ||
          !rosidl_runtime_c__uint8__Sequence__init(&image.data,latest.size()) ||
          !rosidl_runtime_c__double__Sequence__init(&camera.d,5))
        throw std::runtime_error("depth ROS allocation");
      image.width = camera.width = info.width;
      image.height = camera.height = info.height;
      image.step = info.width*2; image.is_bigendian = false;
      std::memset(camera.d.data,0,camera.d.size*sizeof(double));
      // CameraInfo describes the virtual rectified depth camera, not a raw sensor.
      camera.k[0]=camera.p[0]=info.fx; camera.k[4]=camera.p[5]=info.fy;
      camera.k[2]=camera.p[2]=info.cx; camera.k[5]=camera.p[6]=info.cy;
      camera.k[8]=camera.p[10]=1;
      camera.r[0]=camera.r[4]=camera.r[8]=1;
      ++connections;
      std::cerr << "depth native-DDS: ready domain=" << domain << " joint=" << joint << '\n';
      while (true) {
        uint64_t t=0,pt=0;
        VisualPose current;
        NearPair pair;
        bool have_depth,have_pose;
        {
          std::unique_lock<std::mutex> lock(mutex);
          wake.wait(lock,[this]{return pending || pose_pending || stop.load();});
          if (stop && !pending && !pose_pending) break;
          have_pose=pose_pending;
          if (have_pose) {
            current=pending_pose;
            pt=pose_stamp;
            pose_pending=false;
          }
          have_depth=pending;
          if (have_depth) {
            t=stamp;
            pair=std::move(latest_pair);
            std::memcpy(image.data.data,latest.data(),latest.size());
            pending=false;
          }
        }
        if (have_pose) {
          tracking.data=current.valid;
          check(rcl_publish(&tracking_pub,&tracking,nullptr),"tracking publish");
          if (current.valid) {
            pose.header.stamp.sec=int32_t(pt/1000000000ULL);
            pose.header.stamp.nanosec=uint32_t(pt%1000000000ULL);
            pose.pose.position.x=current.p[0];pose.pose.position.y=current.p[1];pose.pose.position.z=current.p[2];
            pose.pose.orientation.x=current.q[0];pose.pose.orientation.y=current.q[1];
            pose.pose.orientation.z=current.q[2];pose.pose.orientation.w=current.q[3];
            check(rcl_publish(&pose_pub,&pose,nullptr),"pose publish");++poses;
          }
        }
        if (!have_depth) continue;
        if (near_depth) near_depth->merge(pair,cv::Mat(info.height,info.width,CV_16UC1,image.data.data));
        image.header.stamp.sec=int32_t(t/1000000000ULL);
        image.header.stamp.nanosec=uint32_t(t%1000000000ULL);
        camera.header.stamp=image.header.stamp;
        check(rcl_publish(&info_pub,&camera,nullptr),"CameraInfo publish");
        check(rcl_publish(&image_pub,&image,nullptr),"depth publish");
        ++published;
      }
    } catch (...) { cleanup(); throw; }
    cleanup();
  }
  void run() noexcept {
    setpriority(PRIO_PROCESS,0,5);
    auto options = rcl_get_zero_initialized_init_options();
    bool initialized=false;
    try {
      check(rcl_init_options_init(&options,rcl_get_default_allocator()),"init options");
      initialized=true;
      check(rcl_init_options_set_domain_id(&options,domain),"domain");
      while (!stop) {
        try { session(options); }
        catch (const std::exception& e) {
          std::cerr << "depth native-DDS: " << e.what() << "; retrying\n";
          rcl_reset_error();
        }
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait_for(lock,std::chrono::seconds(1),[this]{return stop.load();});
      }
    } catch (const std::exception& e) {
      std::cerr << "depth native-DDS: communication stopped: " << e.what() << '\n'; rcl_reset_error();
    }
    if (initialized) discard(rcl_init_options_fini(&options));
  }
};
DepthRos::DepthRos(const DepthIntrinsics& info) : impl_(new Impl(info,nullptr,false)) {}
DepthRos::DepthRos(const StereoDepth& stereo,bool near_pass)
    : impl_(new Impl(stereo.intrinsics(),near_pass ? &stereo : nullptr,true)) {}
DepthRos::~DepthRos() = default;
bool DepthRos::submit(uint64_t t, const cv::Mat& depth,const VisualPose& pose,const NearPair& pair) { return impl_->submit(t,depth,pose,pair); }
bool DepthRos::submitPose(uint64_t t,const VisualPose& pose) { return impl_->submitPose(t,pose); }
