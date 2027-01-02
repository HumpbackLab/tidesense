// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef C906_DEPTH
#include "pipeline.hpp"
#include "host.hpp"
#else
#include "us3net.hpp"
#endif
#include "depth_ros.hpp"
#include "live_camera.hpp"
#include "live_imu.hpp"
#include "imu_intrinsics.hpp"
#include <svo/schur_vins.h>
#include "stereo_options.hpp"
#include <svo/imu_handler.h>
#include <svo/stereo_triangulation.h>
#include <svo/tracker/feature_tracker.h>
#include <svo/common/frame.h>
#include <glog/logging.h>
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <time.h>
#include <sys/resource.h>
namespace {
volatile sig_atomic_t stopped=0;
void stop(int) { stopped=1; }
uint64_t now(clockid_t clock=CLOCK_MONOTONIC) {
  timespec t{};if(clock_gettime(clock,&t)) throw std::runtime_error("clock_gettime");
  return uint64_t(t.tv_sec)*1000000000ULL+t.tv_nsec;
}
uint64_t integer(const std::string& s) {
  if(s.empty() || s.find_first_not_of("0123456789")!=std::string::npos) throw std::runtime_error("Expected unsigned integer");
  return std::stoull(s);
}
struct DepthResult { NearPair near_pair;cv::Mat depth;PipelineTiming timing;uint64_t end=0; };
// Exactly one outstanding immutable capture. There is no second camera consumer
// and no lookup of a 'latest' depth/pose when joining results.
class DepthWorker {
  struct Job {std::array<cv::Mat,2> images;PipelineTiming timing;std::promise<DepthResult> promise; };
#ifdef C906_DEPTH
  C906Depth pipeline_;
#else
  US3Net pipeline_;
#endif
  const bool near_enabled_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::shared_ptr<Job> next_;
  bool stop_=false;
  std::thread thread_;
 public:
  DepthWorker(const std::string& calibration,const std::string& model,bool ros):
#ifdef C906_DEPTH
      pipeline_(calibration),near_enabled_(ros),
#else
      pipeline_(calibration,model),near_enabled_(false),
#endif
      thread_([this]{
    // Let the estimator run first on the single A53 during neural inference.
#ifdef C906_DEPTH
    setpriority(PRIO_PROCESS,0,-3);
#else
    setpriority(PRIO_PROCESS,0,3);
#endif
    for(;;) {
      std::shared_ptr<Job> job;
      { std::unique_lock<std::mutex> lock(mutex_);wake_.wait(lock,[this]{return stop_ || bool(next_);});
        if(!next_) return;job=std::move(next_); }
      try { DepthResult result;result.timing=job->timing;
#ifdef C906_DEPTH
        result.depth=pipeline_.compute(job->images[0],job->images[1],result.timing,near_enabled_ ? &result.near_pair : nullptr);
#else
        result.depth=pipeline_.compute(job->images[0],job->images[1],result.timing);
#endif
        result.end=now();job->promise.set_value(std::move(result)); }
      catch(...) { job->promise.set_exception(std::current_exception()); }
    }
  }) {}
  ~DepthWorker() { { std::lock_guard<std::mutex> lock(mutex_);stop_=true; }wake_.notify_one();thread_.join(); }
  const StereoDepth& geometry() const { return pipeline_.geometry(); }
  bool nearPass() const { return near_enabled_; }
  std::future<DepthResult> submit(const LivePair& pair) {
    auto job=std::make_shared<Job>();
    job->images={pair.left,pair.right};
    auto future=job->promise.get_future();
    { std::lock_guard<std::mutex> lock(mutex_);if(next_) throw std::runtime_error("Depth queue overflow");next_=job; }
    wake_.notify_one();return future;
  }
};
}
int main(int argc,char** argv) try {
  const auto bin=executableDirectory();
  std::string calibration=bin+"/../calibration.yaml",ini=bin+"/../sensor_cfg.ini";
  std::string model=bin+"/../us3net.cvimodel";
  std::string helper=bin+"/schurvins_camera",device="auto",profile_path;
  StereoVioOptions options(true);
  auto& features = options.reproj.max_n_features_per_frame;
  auto& seeds = options.depth.max_n_seeds_per_frame;
  auto& keyframes = options.base.max_n_kfs;
  auto& window = options.base.window_size_;
  auto& detector_min = options.detector.min_level;
  auto& fast_threshold = options.detector.threshold_primary;
  uint64_t limit=0;bool no_ros=false;
#ifndef C906_DEPTH
  uint64_t depth_hz=5;
#endif
  if(const char* s=std::getenv("TIDESENSE_VIO_DEPTH_PROFILE")) profile_path=s;
  for(int i=1;i<argc;++i) {
    std::string option=argv[i];
    if(option=="--help") {
      std::cout << "tidesense_vio_depth [--calibration FILE] [--sensor-ini FILE] [--imu auto|/dev/iio:deviceN]\n"
        "  [--camera-helper FILE] [--frames N] [--profile CSV] [--no-ros]\n"
        "  [--detector-min-level 0|1] [--fast-threshold 5..50]\n"
        "  [--features 30..120] [--seeds FEATURES..240] [--keyframes 2..5] [--window 2..4]\n"
#ifndef C906_DEPTH
        "  [--model US3NET.cvimodel] [--depth-hz 0..20] 320x200 learned stereo on the Linux TPU runtime.\n"
#endif
        "Native ROS 2 / Cyclone DDS: ROS_DOMAIN_ID=0..232, optional CYCLONEDDS_URI.\n"
        "Topics: /tidesense/tracking, /tidesense/pose (T_W_B), /tidesense/depth/image_raw (16UC1 mm), depth/camera_info.\n"
        "Same acquisition stamp; pose only during tracking. --no-ros is for profiling.\n";return 0;
    }
    if(option=="--no-ros") { no_ros=true;continue; }
    if(++i==argc) throw std::runtime_error("Missing option value");
    std::string value=argv[i];
    if(option=="--calibration") calibration=value;
#ifndef C906_DEPTH
    else if(option=="--model") model=value;
    else if(option=="--depth-hz") depth_hz=integer(value);
#endif
    else if(option=="--sensor-ini") ini=value;
    else if(option=="--camera-helper") helper=value;
    else if(option=="--imu") device=value;
    else if(option=="--frames") limit=integer(value);
    else if(option=="--detector-min-level") detector_min=int(std::min<uint64_t>(integer(value),INT32_MAX));
    else if(option=="--fast-threshold") fast_threshold=int(std::min<uint64_t>(integer(value),INT32_MAX));
    else if(option=="--features") features=int(std::min<uint64_t>(integer(value),INT32_MAX));
    else if(option=="--seeds") seeds=int(std::min<uint64_t>(integer(value),INT32_MAX));
    else if(option=="--keyframes") keyframes=int(std::min<uint64_t>(integer(value),INT32_MAX));
    else if(option=="--window") window=int(std::min<uint64_t>(integer(value),INT32_MAX));
    else if(option=="--profile") profile_path=value;
    else throw std::runtime_error("Unknown option: "+option);
  }
#ifdef C906_DEPTH
  const uint64_t period=0;
#else
  if(depth_hz>20) throw std::runtime_error("Depth rate must be 0..20 Hz");
  const uint64_t period=depth_hz ? 1000000000ULL/depth_hz : 0;
#endif
  if(detector_min>1 || fast_threshold<5 || fast_threshold>50 || features<30 || features>120 || seeds<features || seeds>240 || keyframes<2 || keyframes>5 || window<2 || window>4)
    throw std::runtime_error("Invalid VIO budget: features 30..120, seeds features..240, keyframes 2..5, window 2..4");
  google::InitGoogleLogging(argv[0]);FLAGS_logtostderr=true;
  cv::setNumThreads(1);cv::setUseOptimized(true);
  auto yaml=YAML::LoadFile(calibration);
  if((yaml["test_only"] && yaml["test_only"].as<bool>()) ||
      (yaml["label"] && yaml["label"].as<std::string>().find("SYNTHETIC")!=std::string::npos))
    throw std::runtime_error("Use real stereo/IMU calibration");
  auto intrinsics=ImuIntrinsics::parse(yaml["imu_params"]);
  if(!yaml["imu_params"]["input_domain"] || yaml["imu_params"]["input_domain"].as<std::string>()!="raw_si" || intrinsics.input_is_corrected)
    throw std::runtime_error("Live IMU requires uncorrected raw_si input");
  auto cams=svo::CameraBundle::loadFromYaml(calibration);
  if(!cams || cams->numCameras()!=2) throw std::runtime_error("Two cameras required");
  for(int i=0;i<2;++i) if(cams->getCamera(i).imageWidth()!=640 || cams->getCamera(i).imageHeight()!=400)
    throw std::runtime_error("VIO requires 640x400 calibration");
  auto imu_cal=svo::ImuHandler::loadCalibrationFromFile(calibration);
  if(imu_cal.imu_rate!=200 || imu_cal.delay_imu_cam!=0) throw std::runtime_error("Require 200Hz IMU and pre-aligned camera timestamps");
  auto imu=std::make_shared<svo::ImuHandler>(imu_cal,svo::ImuHandler::loadInitializationFromFile(calibration),svo::IMUHandlerOptions());
  int64_t camera_offset=yaml["live_camera_time_offset_ns"]?yaml["live_camera_time_offset_ns"].as<int64_t>():0;
  if(camera_offset < -1000000000LL || camera_offset > 1000000000LL) throw std::runtime_error("Camera offset exceeds one second");
  svo::FrameHandlerStereo vio(options.base, options.depth, options.detector, options.init,
      svo::StereoTriangulationOptions(), options.reproj, svo::FeatureTrackerOptions(), cams);
  vio.setImuHandler(imu);vio.start();
#ifdef C906_DEPTH
  std::cerr << "Depth backend: C906 FreeRTOS + TPU (exclusive)\n";
#else
  std::cerr << "Depth backend: US3Net BF16 (Linux TPU), model=" << model << std::endl;
#endif
  DepthWorker worker(calibration,model,!no_ros);
  std::unique_ptr<DepthRos> ros;
  if(!no_ros) {
    ros.reset(new DepthRos(worker.geometry(),worker.nearPass()));
  }
  std::ofstream profile;
  if(!profile_path.empty()) {
    profile.exceptions(std::ios::failbit|std::ios::badbit);profile.open(profile_path);
    profile << "frame,sequence,left_ns,right_ns,stamp_ns,ros_ns,begin_ns,vio_end_ns,depth_end_ns,end_ns,vio_cpu_ms,depth_cpu_ms,downsample_ms,rectify_ms,prefilter_ms,match_ms,filter_ms,tracking,imu_ready,tracking_stage,tracking_quality,valid_depth,ros_queued,px,py,pz,qx,qy,qz,qw,depth_stamp_ns\n";
  }
  struct sigaction sa{};sa.sa_handler=stop;sigaction(SIGINT,&sa,nullptr);sigaction(SIGTERM,&sa,nullptr);
  int64_t ros_offset=int64_t(now(CLOCK_REALTIME))-int64_t(now());
  LiveCamera camera(helper,ini);
  { LivePair warmup;if(!camera.next(warmup,stopped)) return 0; }
  LiveImu live_imu(device);
  uint64_t ready=now()+100000000ULL,last_imu=0,last_image=0;
  uint64_t frames=0,tracked=0,fused=0,queued=0,first=0,last=0,previous_sequence=0,skipped=0,overruns=0;
  double total_wall=0;
  std::cerr << "vio-depth: one capture, A53 SchurVINS 640x400 + TPU depth 320x200; nominal 20Hz\n";
  std::cerr << "VIO budget: detector_min=" << detector_min << " FAST=" << fast_threshold << " features=" << features
    << " seeds=" << seeds << " keyframes=" << keyframes << " window=" << window << '\n';
  // At most one inference, no backlog. A delayed result keeps the original
  // acquisition timestamp, independent of the current VIO frame.
  std::future<DepthResult> future;
  uint64_t inference_stamp=0,next_depth=0,inferred=0;
  while(!stopped && (!limit || frames<limit)) {
    LivePair pair;if(!camera.next(pair,stopped)) break;
    auto& h=pair.header;
    if(!(h.flags & CAMERA_FSIN)) throw std::runtime_error("Both cameras require FSIN hardware synchronization");
    if((h.left_ns>h.right_ns?h.left_ns-h.right_ns:h.right_ns-h.left_ns)>10000000ULL)
      throw std::runtime_error("Stereo VI skew exceeds 10ms");
    if(h.left_ns>uint64_t(INT64_MAX)-1000000000ULL || (camera_offset<0 && h.left_ns<=uint64_t(-camera_offset)))
      throw std::runtime_error("Camera timestamp overflow");
    uint64_t t=uint64_t(int64_t(h.left_ns)+camera_offset);
    if(t<ready) continue;
    if(t<=last_image || (frames && h.sequence<=previous_sequence)) throw std::runtime_error("Non-increasing capture identity");
    if(frames) skipped+=h.sequence-previous_sequence-1;
    previous_sequence=h.sequence;last_image=t;
    if(!first) first=t;last=t;
    auto samples=live_imu.through(t,stopped);if(stopped) break;
    for(auto sample:samples) {
      if(sample.stamp_ns<=last_imu || (!last_imu && sample.stamp_ns>=t)) throw std::runtime_error("Invalid IMU interpolation coverage");
      last_imu=sample.stamp_ns;sample=intrinsics.apply(sample);
      imu->addImuMeasurement(svo::ImuMeasurement(last_imu*1e-9,
        Eigen::Vector3d(sample.gyro[0],sample.gyro[1],sample.gyro[2]),
        Eigen::Vector3d(sample.accel[0],sample.accel[1],sample.accel[2])));
    }
    if(last_imu<=t) throw std::runtime_error("IMU does not extend past the image");
    uint64_t begin=now();
    if (!period) future=worker.submit(pair);
    uint64_t cpu_begin=now(CLOCK_THREAD_CPUTIME_ID);
    svo::Quaternion rotation;bool attitude=true;
    if(!vio.hasStarted()) {
      attitude=imu->getInitialAttitude(t*1e-9,rotation);
      if(attitude) vio.setRotationPrior(rotation);
    } else if(vio.getLastFrames() && imu->getRelativeRotationPrior(vio.getLastFrames()->getMinTimestampSeconds(),t*1e-9,false,rotation))
      vio.setRotationIncrementPrior(rotation);
    if(attitude) vio.addImageBundle({pair.left,pair.right},t);
    uint64_t vio_end=now();double vio_cpu=(now(CLOCK_THREAD_CPUTIME_ID)-cpu_begin)*1e-6;
    VisualPose pose;auto f=vio.getLastFrames();bool imu_ready=f && f->imu_ready_;
    // Never attach a previous pose to the current depth image.
    if(attitude && f && options.tracking(vio) && uint64_t(f->getMinTimestampNanoseconds())==t) {
      auto T=f->get_T_W_B();auto p=T.getPosition();auto q=T.getEigenQuaternion();
      if(!p.allFinite() || !q.coeffs().allFinite()) throw std::runtime_error("Nonfinite VIO pose");
      pose.valid=true;for(int i=0;i<3;++i) pose.p[i]=p[i];for(int i=0;i<4;++i) pose.q[i]=q.coeffs()[i];++tracked;
    }
    fused+=imu_ready;
    if(int64_t(t)+ros_offset<0) throw std::runtime_error("Invalid ROS timestamp");
    uint64_t ros_stamp=uint64_t(int64_t(t)+ros_offset);
    if (ros && !worker.nearPass()) ros->submitPose(ros_stamp,pose);
    DepthResult result;
    uint64_t output_stamp=0;
    bool accepted=false;
    if (future.valid() && (!period || future.wait_for(std::chrono::seconds(0))==std::future_status::ready)) {
      result=future.get();
      ++inferred;
      output_stamp=period ? inference_stamp : ros_stamp;
      accepted=ros && (worker.nearPass() ? ros->submit(output_stamp,result.depth,pose,result.near_pair)
                                          : ros->submit(output_stamp,result.depth));
      queued+=accepted;
    }
    if (period && !future.valid() && t>=next_depth) {
      inference_stamp=ros_stamp;
      future=worker.submit(pair);
      next_depth=(next_depth && t-next_depth<period ? next_depth : t)+period;
    }
    uint64_t end=now();double wall=(end-begin)*1e-6;total_wall+=wall;overruns+=wall>50;
    if(profile.is_open()) {
      auto& d=result.timing;
      profile << frames << ',' << h.sequence << ',' << h.left_ns << ',' << h.right_ns << ',' << t << ',' << ros_stamp
        << ',' << begin << ',' << vio_end << ',' << result.end << ',' << end << std::setprecision(10)
        << ',' << vio_cpu << ',' << d.cpu << ',' << d.downsample << ',' << d.rectify << ',' << d.prefilter << ',' << d.match << ',' << d.filter
        << ',' << pose.valid << ',' << imu_ready << ',' << svo::kStageName.at(vio.stage())
        << ',' << svo::kTrackingQualityName.at(vio.trackingQuality()) << ',' << (result.depth.empty()?0:cv::countNonZero(result.depth)) << ',' << accepted;
      for(auto v:pose.p) profile << ',' << v;for(auto v:pose.q) profile << ',' << v;profile << ',' << output_stamp << '\n';
    }
    if(++frames%100==0) std::cerr << "vio-depth: frames=" << frames << " tracked=" << tracked << " fused=" << fused
      << " pair_hz=" << (frames-1)*1e9/(last-first) << " skipped=" << skipped << " mean_join_ms=" << total_wall/frames << '\n';
  }
  if (future.valid()) {
    auto result=future.get();
    ++inferred;
    queued+=ros && ros->submit(inference_stamp,result.depth);
  }
  live_imu.stop();int status=camera.stop();live_imu.report();camera.report();
  std::cerr << "vio-depth final: frames=" << frames << " poses=" << tracked << " fused=" << fused << " inferred=" << inferred << " queued=" << queued
    << " pair_hz=" << (frames>1?(frames-1)*1e9/(last-first):0) << " skipped=" << skipped << " over_50ms=" << overruns
    << " mean_join_ms=" << (frames?total_wall/frames:0) << '\n';
  return status;
} catch(const std::exception& e) { std::cerr << "vio-depth: " << e.what() << '\n';return 1; }
