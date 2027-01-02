// SPDX-License-Identifier: GPL-3.0-or-later
#include "cpu_offload.hpp"
#include "image_offload.hpp"
#include "tensor_dma.hpp"
#include <string>
#include <cvi_sys.h>
#include <runtime/neuron.hpp>
#include <memory>
#include <rtos_cmdqu.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {
static_assert(sizeof(us3_control)==64 && sizeof(us3_buffer)<=US3_BYTES, "US3 ABI");
static_assert(offsetof(us3_buffer,grid)%64==0 && offsetof(us3_buffer,output)%64==0, "cache alignment");

struct Session {
  TensorDma dma;
  int fd=-1;
  CVI_U64 phys=0;
  us3_buffer* b=nullptr;
  uint32_t sequence=0;
  bool enabled=false, in_flight=false;
  uint64_t calibration=0;
  bool image_io=false;
  uint64_t ticks[US3_DEPTH+1]{}, calls[US3_DEPTH+1]{};

  Session() {
    const char* opt=std::getenv("TIDESENSE_C906_US3NET");
    if (!opt || std::strcmp(opt,"1")) return;
    fd=open("/dev/" RTOS_CMDQU_DEV_NAME,O_RDWR|O_CLOEXEC);
    if (fd<0 || flock(fd,LOCK_EX|LOCK_NB)!=0) {
      std::perror("US3Net mailbox unavailable, using A53");
      return;
    }
    void *ptr=nullptr;
    if (CVI_SYS_IonAlloc_Cached(&phys,&ptr,"us3_ops",US3_BYTES) || !ptr) {
      std::fprintf(stderr,"US3Net ION unavailable, using A53\n");
      return;
    }
    b=static_cast<us3_buffer*>(ptr);
    if ((phys&4095) || phys<0x80000000u || phys>0x8ff40000u-US3_BYTES ||
        CVI_SYS_IonFlushCache(phys,b,US3_BYTES)) {
      std::fprintf(stderr,"US3Net invalid ION allocation, using A53\n");
      return;
    }
    us3_control ping{};
    ping.op=US3_PING;
    enabled=send(ping);
    image_io=enabled && (b->control.reserved & US3_FEATURE_IO);
    if (enabled) dma.enable(image_io);
    if (enabled) std::fprintf(stderr,"US3Net C906 mailbox ready, ABI %u image_io=%d\n",US3_ABI,image_io);
  }
  ~Session() {
    if (sequence) {
      std::fprintf(stderr,"US3Net C906 interp=%llu grid=%llu interp_total_ms=%.3f grid_total_ms=%.3f\n",
        (unsigned long long)calls[1],(unsigned long long)calls[2],ticks[1]/25000.,ticks[2]/25000.);
    }
    if (calls[US3_RECTIFY]) {
      std::fprintf(stderr,"US3Net C906 rectify=%llu depth=%llu rectify_total_ms=%.3f depth_total_ms=%.3f\n",
        (unsigned long long)calls[US3_RECTIFY],(unsigned long long)calls[US3_DEPTH],
        ticks[US3_RECTIFY]/25000.,ticks[US3_DEPTH]/25000.);
    }
    if (in_flight) {
      // Do not recycle an ION buffer that firmware could still own. A late
      // acknowledgement can release it on stop; otherwise retain both
      // allocation and exclusive lock until process exit, bounded to one.
      auto& h=b->control;
      if (CVI_SYS_IonInvalidateCache(phys,&h,sizeof(h)) ||
          h.magic!=US3_MAGIC || h.abi!=US3_ABI || h.done!=sequence) {
        std::fprintf(stderr,"US3Net C906 unacknowledged command, quarantining ION and mailbox until exit\n");
        return;
      }
    }
    if (b) CVI_SYS_IonFree(phys,b);
    if (fd>=0) close(fd);
  }
  bool flush(void *ptr,size_t bytes) {
    return CVI_SYS_IonFlushCache(address(ptr),ptr,bytes)==0;
  }
  uint32_t address(void* ptr) const {
    return phys+(static_cast<uint8_t*>(ptr)-reinterpret_cast<uint8_t*>(b));
  }
  bool fail(const char* what) {
    std::fprintf(stderr,"US3Net C906 %s failed at seq=%u, status=%d done=%u, using A53\n",
                 what,sequence,in_flight ? -999 : b->control.status,in_flight ? 0u : b->control.done);
    enabled=false;
    return false;
  }
  bool send(us3_control request,bool staged=false,bool dma_output=false) {
    if (!++sequence) ++sequence;
    request.magic=US3_MAGIC;
    request.abi=US3_ABI;
    request.sequence=sequence;
    request.status=-999;
    auto& h=b->control;
    h=request;
    const unsigned input=request.n*request.c*request.ih*request.iw;
    const unsigned points=request.n*request.oh*request.ow;
    const size_t input_bytes=request.op==US3_RECTIFY ? sizeof(b->reduced) :
        request.op==US3_DEPTH ? US3_PIXELS*sizeof(float) : input*sizeof(float);
    const size_t output_bytes=request.op==US3_RECTIFY ? sizeof(b->rectified) :
        request.op==US3_DEPTH ? sizeof(b->depth) : points*request.c*sizeof(float);
    if (!flush(&h,sizeof(h)+(staged ? 0 : input_bytes))) return fail("flush");
    if (!staged && request.op==US3_GRID && !flush(b->grid,points*2*sizeof(float))) return fail("grid flush");
    cmdqu_t q{};
    q.ip_id=IP_SYSTEM;
    q.cmd_id=US3_CMD;
    q.resv.mstime=500;
    q.param_ptr=phys;
    // On this SDK the ioctl may return zero even on timeout. The completion
    // flag in the cache-invalidated payload is authoritative.
    in_flight=true;
    if (ioctl(fd,RTOS_CMDQU_SEND_WAIT,&q)<0 ||
        CVI_SYS_IonInvalidateCache(phys,&h,sizeof(h)) ||
        h.magic!=US3_MAGIC || h.abi!=US3_ABI || h.done!=sequence)
      return fail("mailbox");
    in_flight=false;
    if (h.status) return fail("kernel");
    if (!dma_output && output_bytes && CVI_SYS_IonInvalidateCache(address(b->output),b->output,output_bytes))
      return fail("output invalidate");
    calls[request.op]++;
    ticks[request.op]+=h.ticks;
    return true;
  }
};
thread_local std::unique_ptr<Session> session;
}
namespace cvi {
namespace runtime {
us3_buffer* beginImages(const ImageTables& t) {
  if (!session) session.reset(new Session);
  auto& s=*session;
  if (!s.enabled || !s.image_io) return nullptr;
  auto* b=s.b;
  if (s.calibration!=t.id) {
    for (int i=0;i<2;++i) {
      std::memcpy(b->packed[i],t.packed[i],sizeof(b->packed[i]));
      std::memcpy(b->valid[i],t.valid[i],sizeof(b->valid[i]));
    }
    std::memcpy(b->lut,t.lut,sizeof(b->lut));
    b->scale=t.scale;
    if (!s.flush(b->packed,offsetof(us3_buffer,scratch)-offsetof(us3_buffer,packed))) {
      s.fail("calibration flush");
      return nullptr;
    }
    s.calibration=t.id;
  }
  return b;
}
bool rectifyImages() {
  if (!session || !session->enabled || !session->calibration) return false;
  us3_control request{};
  request.op=US3_RECTIFY;
  request.reserved=US3_FEATURE_IO;
  return session->send(request);
}
bool convertDepth(const float* disparity, uint16_t* depth) {
  if (!session || !session->enabled || !session->calibration) return false;
  auto* b=session->b;
  std::memcpy(b->input,disparity,US3_PIXELS*sizeof(float));
  us3_control request{};
  request.op=US3_DEPTH;
  request.reserved=US3_FEATURE_IO;
  if (!session->send(request)) return false;
  // The published image can outlive both this frame and the ION allocation.
  std::memcpy(depth,b->depth,sizeof(b->depth));
  return true;
}
bool offloadActive() noexcept {
  return session && session->enabled && (session->calls[US3_INTERP] || session->calls[US3_GRID]);
}
bool imageOffloadActive() noexcept {
  return offloadActive() && session->calls[US3_RECTIFY] && session->calls[US3_DEPTH];
}
bool tensorDmaActive() noexcept {
  return offloadActive() && session->dma.fd>=0 && session->dma.copies;
}
void releaseOffload() noexcept { session.reset(); }
bool offload_bilinear(Neuron& input,Neuron& output,Neuron* grid) {
  if (input.fmt!=CVI_FMT_FP32 || output.fmt!=CVI_FMT_FP32 ||
      input.shape.size()!=4 || output.shape.size()!=4) return false;
  const int n=input.shape[0],c=input.shape[1],ih=input.shape[2],iw=input.shape[3];
  const int oh=output.shape[2],ow=output.shape[3];
  if (output.shape[0]!=n || output.shape[1]!=c) return false;
  us3_control request{};
  request.op=grid ? US3_GRID : US3_INTERP;
  request.n=n; request.c=c; request.ih=ih; request.iw=iw; request.oh=oh; request.ow=ow;
  if (!us3_shape(&request)) return false;
  if (grid && (grid->fmt!=CVI_FMT_FP32 || grid->shape.size()!=4 ||
               grid->shape[0]!=n || grid->shape[1]!=oh || grid->shape[2]!=ow || grid->shape[3]!=2))
    return false;
  if (!session) session.reset(new Session);
  auto& s=*session;
  if (!s.enabled) return false;
  const size_t input_bytes=n*c*ih*iw*sizeof(float);
  const size_t grid_bytes=n*oh*ow*2*sizeof(float);
  const size_t bytes=n*c*oh*ow*sizeof(float);
  // Session creation and every prior CPU write flushed the staging area.
  const bool staged=s.dma.stage(input,s.address(s.b->input),input_bytes) &&
      (!grid || s.dma.stage(*grid,s.address(s.b->grid),grid_bytes));
  if (!staged) {
    if (grid) std::memcpy(s.b->grid,grid->cpu_data<float>(),grid_bytes);
    std::memcpy(s.b->input,input.cpu_data<float>(),input_bytes);
  }
  const bool dma_output=s.dma.eligible(output,bytes);
  if (!s.send(request,staged,dma_output)) return false;
  if (dma_output) {
    if (!CVI_SYS_IonInvalidateCache(output.paddr(),output.sys_mem(),bytes) &&
        s.dma.copy(output.paddr(),s.address(s.b->output),bytes)) {
      output.setState(Neuron::TPU_MEM);
      return true;
    }
    if (CVI_SYS_IonInvalidateCache(s.address(s.b->output),s.b->output,bytes))
      return s.fail("output invalidate");
  }
  float *dst=output.cpu_data<float>();
  std::memcpy(dst,s.b->output,bytes);
  // For an ION-backed activation cpu_data() maps the TPU tensor itself.
  // Publish only the output lines. Neuron::toTpu() would also invalidate
  // the entire 1.1 MiB activation arena after each of the seven kernels.
  // A later CPU consumer still invalidates its input via Neuron::toCpu().
  // On any other layout or flush failure leave CPU_MEM for the SDK.
  if (TensorDma::mapped(output,bytes) && CVI_SYS_IonFlushCache(output.paddr(),dst,bytes)==0)
    output.setState(Neuron::TPU_MEM);
  return true;
}
}
}
