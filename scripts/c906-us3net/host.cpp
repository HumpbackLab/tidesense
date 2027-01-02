// SPDX-License-Identifier: GPL-3.0-or-later
#include "cpu_offload.hpp"
#include "shared.h"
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
  int fd=-1;
  CVI_U64 phys=0;
  us3_buffer* b=nullptr;
  uint32_t sequence=0;
  bool enabled=false, in_flight=false;
  uint64_t ticks[3]{}, calls[3]{};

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
    if (enabled) std::fprintf(stderr,"US3Net C906 mailbox ready, ABI %u\n",US3_ABI);
  }
  ~Session() {
    if (sequence) {
      std::fprintf(stderr,"US3Net C906 interp=%llu grid=%llu interp_total_ms=%.3f grid_total_ms=%.3f\n",
        (unsigned long long)calls[1],(unsigned long long)calls[2],ticks[1]/25000.,ticks[2]/25000.);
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
  bool send(us3_control request) {
    if (!++sequence) ++sequence;
    request.magic=US3_MAGIC;
    request.abi=US3_ABI;
    request.sequence=sequence;
    request.status=-999;
    auto& h=b->control;
    h=request;
    const unsigned input=request.n*request.c*request.ih*request.iw;
    const unsigned points=request.n*request.oh*request.ow;
    if (!flush(&h,sizeof(h)+input*sizeof(float))) return fail("flush");
    if (request.op==US3_GRID && !flush(b->grid,points*2*sizeof(float))) return fail("grid flush");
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
    if (points && CVI_SYS_IonInvalidateCache(address(b->output),b->output,points*request.c*sizeof(float)))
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
bool offloadActive() noexcept {
  return session && session->enabled && (session->calls[US3_INTERP] || session->calls[US3_GRID]);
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
  if (grid) std::memcpy(s.b->grid,grid->cpu_data<float>(),n*oh*ow*2*sizeof(float));
  std::memcpy(s.b->input,input.cpu_data<float>(),n*c*ih*iw*sizeof(float));
  if (!s.send(request)) return false;
  std::memcpy(output.cpu_data<float>(),s.b->output,n*c*oh*ow*sizeof(float));
  return true;
}
}
}
