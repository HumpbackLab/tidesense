// SPDX-License-Identifier: GPL-3.0-or-later
#include "host.hpp"
#include "shared.h"
#include <cvi_sys.h>
#include <algorithm>
#include <ctime>
#include <cstdlib>
#include <iostream>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <stdexcept>
#include <system_error>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <unistd.h>

extern "C" {
int cvi181x_dmabuf_size(uint8_t*,size_t,size_t*,size_t*);
int cvi181x_dmabuf_convert(uint8_t*,size_t,uint8_t*);
int cvi181x_dmabuf_relocate(uint8_t*,uint64_t,uint32_t,uint32_t);
}

namespace {
double cpu_ms() {
  timespec t{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);
  return t.tv_sec*1000.0+t.tv_nsec*1e-6;
}
void maps(depth_buffer& b,const StereoDepth& g) {
  const auto& k=g.intrinsics();
  // Swap before pooling, so slot 0 always corresponds to the calibrated reference.
  for (int i=1;i<512;i++) {
    double z=k.fx*k.baseline*16000./i;
    b.mm[i]=z>=1 && z<=65535 ? std::lround(z) : 0;
  }
  for (int side=0;side<2;side++) {
    int cam=side^k.reference;
    for (int y=0;y<DH;y++) for (int x=0;x<DW;x++) {
      auto p=g.coordinates(cam).at<cv::Vec2s>(y,x);
      int u=p[0],v=p[1];
      uint32_t m=g.fractions(cam).at<uint16_t>(y,x)<<16;
      if (unsigned(u)<DW-1 && unsigned(v)<DH-1) m|=v*DW+u;
      else if (u < -1 || v < -1 || u >= DW || v >= DH) {
        // All four neighbours are outside. Clamping to -1 while retaining
        // the fractions would leak the first row/column into zero padding.
        m=0x80000000u;
      } else {
        ++u;
        ++v;
        m|=0x80000000u | u | ((v&127)<<9) | ((v>>7)<<26);
      }
      b.map[side][y*DW+x]=m;
      b.valid[side][y*DW+x]=g.valid(cam).at<uint8_t>(y,x);
    }
  }
}
}

struct C906Depth::Session {
  int fd=-1;
  CVI_U64 phys=0;
  depth_buffer *b=nullptr;
  size_t next=offsetof(depth_buffer,programs);
  ~Session() {
    if (b) CVI_SYS_IonFree(phys,b);
    if (fd>=0) close(fd);
  }
  uint32_t address(const void* p) const {
    return phys+(static_cast<const uint8_t*>(p)-reinterpret_cast<const uint8_t*>(b));
  }
  depth_job compile(std::vector<uint8_t> cmd) {
    size_t bytes=0,pmu=0;
    if (cvi181x_dmabuf_size(cmd.data(),cmd.size(),&bytes,&pmu) || !bytes ||
        next+bytes>DEPTH_BYTES) throw std::runtime_error("Invalid TPU DMA size");
    auto dst=reinterpret_cast<uint8_t*>(b)+next;
    if (cvi181x_dmabuf_convert(cmd.data(),cmd.size(),dst) ||
        cvi181x_dmabuf_relocate(dst,phys+next,bytes,0))
      throw std::runtime_error("Could not relocate TPU descriptors");
    auto h=reinterpret_cast<tpu_probe_dma_header*>(dst);
    if (!h->cpu_count || h->cpu_count>16 || h->tiu_count>4096 || h->tdma_count>512)
      throw std::runtime_error("Unexpected TPU descriptor counts: "+std::to_string(h->tiu_count));
    depth_job j{uint32_t(next),uint32_t(bytes),0,0,0,0};
    next=(next+bytes+255)&~size_t(255);
    return j;
  }
  void append(depth_job job) {
    auto& c=b->control;
    if (c.count>=DEPTH_TILES) throw std::runtime_error("Too many depth tiles");
    c.jobs[c.count++]=job;
  }
  void setup(const StereoDepth& g) {
    fd=open("/dev/c906-tpu-probe",O_RDWR|O_CLOEXEC);
    if (fd<0 || flock(fd,LOCK_EX|LOCK_NB)<0)
      throw std::system_error(errno,std::generic_category(),"C906 TPU bridge");
    void *ptr=nullptr;
    if (CVI_SYS_IonAlloc_Cached(&phys,&ptr,"c906_depth",DEPTH_BYTES) || !ptr)
      throw std::runtime_error("Depth ION allocation failed");
    b=static_cast<depth_buffer*>(ptr);
    if ((phys&255) || phys<0x80000000u || phys>0x8ff40000u-DEPTH_BYTES)
      throw std::runtime_error("Unsupported ION range");
    std::memset(b,0,DEPTH_BYTES);
    maps(*b,g);
    auto& c=b->control;
    c.abi=DEPTH_ABI;
    const char *mode=std::getenv("C906_DEPTH_MATCHER");
    if (mode && std::strcmp(mode,"sad") && std::strcmp(mode,"sgm"))
      throw std::runtime_error("C906_DEPTH_MATCHER must be sad or sgm");
    c.sgm=mode && !std::strcmp(mode,"sgm");
    std::cerr << "C906 matcher: " << (c.sgm ? "sgm (two paths, 8x6 grid)" : "sad") << std::endl;
    c.probe.magic=TPU_PROBE_MAGIC;
    c.probe.version=TPU_PROBE_VERSION;
    c.probe.operation=DEPTH_OPERATION;
    for (int y=0;y<DH;) {
      int rows=std::min(16,DH-y), channels=std::min(8,(DH-y)/rows);
      auto job=compile(stereoPoolCommands(channels,rows));
      for (int s=0;s<2;s++) {
        job.addr2=address(b->raw[s])+y*4*DW;
        job.addr3=address(b->reduced[s])+y*DW;
        append(job);
      }
      y+=channels*rows;
    }
    c.pool_count=c.count;
    std::map<std::tuple<int,int,int>,depth_job> programs;
    for (int y=7;y<DH-7;) {
      int rows=std::min(6,DH-7-y),channels=std::min(8,(DH-7-y)/rows);
      for (int x=38;x<DW-7;x+=64) {
        int w=std::min(64,DW-7-x);
        auto key=std::make_tuple(channels,rows,w);
        if (!programs.count(key)) programs[key]=compile(stereoSadCommands(channels,rows,w,c.sgm));
        auto job=programs.at(key);
        job.addr2=address(b->filtered[0])+(y-7)*DW+x-7;
        job.addr3=address(b->filtered[1])+(y-7)*DW+x-38;
        job.addr4=address(b->sad)+y*DW+x;
        if (c.sgm) job.addr5=address(b->grid[(y-7)/6][(x-38)/8]);
        append(job);
      }
      y+=rows*channels;
    }
    if (CVI_SYS_IonFlushCache(phys,b,next)) throw std::runtime_error("Depth ION setup flush");
  }
};

C906Depth::C906Depth(const std::string& path):geometry_(path,DW,32,true),session_(new Session) {
  session_->setup(geometry_);
}
C906Depth::~C906Depth()=default;

cv::Mat C906Depth::compute(const cv::Mat& left,const cv::Mat& right,PipelineTiming& timing,NearPair* near_pair) {
  double start=cpu_ms();
  auto& s=*session_;
  auto& b=*s.b;
  auto& c=b.control;
  const cv::Mat *images[]={&left,&right};
  for (int side=0;side<2;side++) {
    auto src=images[side];
    if (src->size()!=cv::Size(640,400) || src->type()!=CV_8UC1)
      throw std::runtime_error("Expected a 640x400 mono8 pair");
    cv::Mat dst(400,640,CV_8UC1,b.raw[side^intrinsics().reference]);
    src->copyTo(dst);
  }
  uint32_t seq=c.sequence+1;
  if (!seq) seq=1;
  c.sequence=seq;
  c.done=0;
  c.probe.status=-999;
  uint32_t addr=s.phys;
  if (CVI_SYS_IonFlushCache(addr,&b,offsetof(depth_buffer,depth)))
    throw std::runtime_error("Depth input flush");
  if (ioctl(s.fd,DEPTH_IOCTL,&addr)<0)
    throw std::system_error(errno,std::generic_category(),"C906 depth mailbox");
  if (CVI_SYS_IonInvalidateCache(addr,&b,TPU_PROBE_CONTROL_BYTES) ||
      c.probe.status || c.done!=seq || c.probe.completed!=c.count)
    throw std::runtime_error("C906 depth status="+std::to_string(c.probe.status)+
                             " completed="+std::to_string(c.probe.completed));
  if (CVI_SYS_IonInvalidateCache(s.address(b.depth),b.depth,sizeof(b.depth)))
    throw std::runtime_error("Depth output invalidate");
  if (near_pair) {
    // depth_process cleans both rectified images before mailbox completion.
    if (CVI_SYS_IonInvalidateCache(s.address(b.rect),b.rect,sizeof(b.rect)))
      throw std::runtime_error("Rectified stereo invalidate");
    *near_pair=NearDepth::reduce(cv::Mat(DH,DW,CV_8UC1,b.rect[0]),cv::Mat(DH,DW,CV_8UC1,b.rect[1]));
  }
  auto depth=cv::Mat(DH,DW,CV_16UC1,b.depth).clone();
  timing={c.ticks[0]/25000.,c.ticks[1]/25000.,c.ticks[2]/25000.,
          c.ticks[3]/25000.,c.ticks[4]/25000.,cpu_ms()-start};
  return depth;
}
