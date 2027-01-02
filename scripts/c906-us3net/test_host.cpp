// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the real host transport, mocking only the device and tensors.
#include "cpu_offload.hpp"
#include "shared.h"
#include <cvi_sys.h>
#include <rtos_cmdqu.h>
#include <sys/ioctl.h>
#include <cstdarg>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <runtime/neuron.hpp>

namespace {
us3_buffer mem;
int allocations=0,released=0,cmds=0;
bool timeout=false;
}
extern "C" {
int __wrap_open(const char*,int,...) { return 345; }
int __wrap_flock(int,int) { return 0; }
int __wrap_close(int f) { assert(f==345);return 0; }
int __wrap_ioctl(int fd,unsigned long cmd,...) {
  va_list args;
  va_start(args,cmd);
  auto q=va_arg(args,cmdqu_t*);
  va_end(args);
  assert(fd==345 && cmd==RTOS_CMDQU_SEND_WAIT && q->param_ptr==0x81000000u && q->cmd_id==US3_CMD);
  auto& h=mem.control;
  cmds++;
  if (!timeout) {
    h.status=0;h.done=h.sequence;
    mem.output[0]=72.f;
  }
  return 0;
}
CVI_S32 CVI_SYS_IonFree(CVI_U64 phys,void* b) {
  assert(phys==0x81000000u && b==&mem);released++;return 0;
}
CVI_S32 CVI_SYS_IonAlloc_Cached(CVI_U64 *phys,void **b,const char*,CVI_U32 size) {
  assert(size==US3_BYTES); *phys=0x81000000u;*b=&mem;allocations++;return 0;
}
CVI_S32 CVI_SYS_IonFlushCache(CVI_U64,void*,CVI_U32) {return 0;}
CVI_S32 CVI_SYS_IonInvalidateCache(CVI_U64,void*,CVI_U32) {return 0;}
}
using namespace cvi::runtime;
Neuron::Neuron(void*,const void*,void*,const char*) {
  _cpu_mem=new uint8_t[400000](); fmt=CVI_FMT_FP32;
}
Neuron::~Neuron() {delete[] _cpu_mem;}
int main() {
  Neuron a(nullptr,nullptr,nullptr,nullptr),b(nullptr,nullptr,nullptr,nullptr);
  a.shape={1,1,13,20};b.shape={1,1,208,320};
  unsetenv("TIDESENSE_C906_US3NET");
  assert(!offload_bilinear(a,b,nullptr));
  assert(!offloadActive() && !allocations && !cmds);
  releaseOffload();
  setenv("TIDESENSE_C906_US3NET","1",1);
  for (int k=0;k<5;++k) {
    assert(offload_bilinear(a,b,nullptr));
    assert(offloadActive() && b.cpu_data<float>()[0]==72.f);
    releaseOffload();
    assert(!offloadActive() && allocations==released);
  }
  b.shape[3]=321;
  assert(!offload_bilinear(a,b,nullptr));
  assert(cmds==10 && allocations==5); // Unrecognized shape never touched the mailbox.
  b.shape[3]=320;
  assert(offload_bilinear(a,b,nullptr));
  timeout=true;
  assert(!offload_bilinear(a,b,nullptr));
  assert(!offloadActive());
  assert(!offload_bilinear(a,b,nullptr));
  assert(cmds==13 && allocations==6);
  // Late completion allows safe release. No completion requires quarantine.
  mem.control.done=mem.control.sequence;
  releaseOffload();
  assert(allocations==released);
  assert(!offload_bilinear(a,b,nullptr));
  releaseOffload();
  assert(allocations==released+1);
  puts("session PASS");
}
