// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the real host transport, mocking only the device and tensors.
#include "cpu_offload.hpp"
#include "image_offload.hpp"
#include <cvi_sys.h>
#include <linux/cvi_tpu_ioctl.h>
#include <rtos_cmdqu.h>
#include <sys/ioctl.h>
#include <cstdarg>
#include <cstddef>
#include <cassert>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <runtime/neuron.hpp>

namespace {
us3_buffer mem;
int allocations=0,released=0,cmds=0;
bool timeout=false, reject_tables=false;
int table_uploads=0;
alignas(64) float activation[208*320];
constexpr CVI_U64 activation_phys=0x82000000u;
int tensor_flushes=0,sdk_flushes=0;
bool fail_flush=false;
cvi_tdma_copy_arg pending{};
bool interrupt_wait=false,fail_submit=false;
int completion=0,dma_waits=0,dma_closed=0;
bool wrong_seq=false,fail_wait=false;
uint64_t features=0;
constexpr CVI_U64 staging_phys=0x81000000u;
}
extern "C" {
int __wrap_open(const char* path,int,...) {
  return std::strcmp(path,"/dev/cvi-tpu0")==0 ? 346 : 345;
}
int __wrap_flock(int,int) { return 0; }
int __wrap_close(int f) {
  assert(!pending.seq_no);
  if (f==346) ++dma_closed;
  else assert(f==345);
  return 0;
}
int __wrap_ioctl(int fd,unsigned long cmd,...) {
  va_list args;
  va_start(args,cmd);
  if (cmd==CVITPU_SUBMIT_PIO) {
    assert(fd==346 && !pending.seq_no);
    auto copy=va_arg(args,cvi_tdma_copy_arg*);
    va_end(args);
    assert(copy->seq_no && copy->leng_bytes==sizeof(activation));
    if (fail_submit) { errno=ENOMEM;return -1; }
    pending=*copy;
    return 0;
  }
  if (cmd==CVITPU_WAIT_PIO) {
    auto result=va_arg(args,cvi_tdma_wait_arg*);
    va_end(args);
    assert(fd==346 && result->seq_no==pending.seq_no);
    ++dma_waits;
    if (interrupt_wait) {interrupt_wait=false;errno=EINTR;return -1;}
    result->ret=completion;
    if (!completion) {
      if (pending.paddr_dst==activation_phys) {
        assert(pending.paddr_src==staging_phys+offsetof(us3_buffer,output));
        std::memcpy(activation,mem.output,sizeof(activation));
      } else {
        assert(pending.paddr_src==activation_phys);
        assert(pending.paddr_dst==staging_phys+offsetof(us3_buffer,input));
        std::memcpy(mem.input,activation,sizeof(activation));
      }
    }
    pending={};
    if (wrong_seq) ++result->seq_no;
    if (fail_wait) { errno=EINVAL;return -1; }
    return 0;
  }
  assert(!pending.seq_no);
  auto q=va_arg(args,cmdqu_t*);
  va_end(args);
  assert(fd==345 && cmd==RTOS_CMDQU_SEND_WAIT && q->param_ptr==0x81000000u && q->cmd_id==US3_CMD);
  auto& h=mem.control;
  cmds++;
  if (!timeout) {
    h.status=0;h.done=h.sequence;
    if (h.op==US3_PING) h.reserved=features;
    if (h.op==US3_RECTIFY) {
      assert(h.reserved==US3_FEATURE_IO && mem.reduced[1][US3_PIXELS-1]==47);
      mem.rectified[0][0]=mem.reduced[0][0];
      mem.rectified[1][US3_PIXELS-1]=92;
    } else if (h.op==US3_DEPTH) {
      assert(h.reserved==US3_FEATURE_IO && mem.input[US3_PIXELS-1]==16.f);
      mem.depth[0]=1032;
      mem.depth[US3_PIXELS-1]=75;
    } else mem.output[0]=72.f;
  }
  return 0;
}
CVI_S32 CVI_SYS_IonFree(CVI_U64 phys,void* b) {
  assert(phys==0x81000000u && b==&mem);released++;return 0;
}
CVI_S32 CVI_SYS_IonAlloc_Cached(CVI_U64 *phys,void **b,const char*,CVI_U32 size) {
  assert(size==US3_BYTES); *phys=0x81000000u;*b=&mem;allocations++;return 0;
}
CVI_S32 CVI_SYS_IonFlushCache(CVI_U64 phys,void* ptr,CVI_U32 bytes) {
  if (phys==staging_phys+offsetof(us3_buffer,packed)) {
    assert(ptr==mem.packed && bytes==offsetof(us3_buffer,scratch)-offsetof(us3_buffer,packed));
    ++table_uploads;
    if (reject_tables) return -1;
  }
  if (phys==staging_phys && mem.control.op==US3_RECTIFY && bytes!=US3_BYTES)
    assert(bytes==64+2*US3_PIXELS);
  if (phys==staging_phys && mem.control.op==US3_DEPTH && bytes!=US3_BYTES)
    assert(bytes==64+US3_PIXELS*sizeof(float));
  if (phys==activation_phys) {
    assert(ptr==activation && bytes==sizeof(activation));
    ++tensor_flushes;
    if (fail_flush) return -1;
  }
  return 0;
}
CVI_S32 CVI_SYS_IonInvalidateCache(CVI_U64,void*,CVI_U32) {return 0;}
}
using namespace cvi::runtime;
Neuron::Neuron(void*,const void*,void*,const char* mapped) {
  fmt=CVI_FMT_FP32;
  if (mapped) {
    _vaddr=reinterpret_cast<uint8_t*>(activation);
    _paddr=activation_phys;
    _size=sizeof(activation);
  } else {
    _cpu_mem=new uint8_t[400000]();
  }
}
void Neuron::toTpu() {
  if (_state!=TPU_MEM) ++sdk_flushes;
  _state=TPU_MEM;
}
Neuron::~Neuron() {delete[] _cpu_mem;}
int main() {
  unsetenv("TIDESENSE_US3NET_TDMA");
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
  timeout=false;
  Neuron mapped(nullptr,nullptr,nullptr,"ion");
  mapped.shape=b.shape;
  assert(offload_bilinear(a,mapped,nullptr));
  mapped.toTpu();
  assert(activation[0]==72.f && tensor_flushes==1 && sdk_flushes==0);
  fail_flush=true;
  assert(offload_bilinear(a,mapped,nullptr));
  mapped.toTpu();
  assert(tensor_flushes==2 && sdk_flushes==1);
  mapped.aligned=true;
  assert(offload_bilinear(a,mapped,nullptr));
  mapped.toTpu();
  assert(tensor_flushes==2 && sdk_flushes==2);
  releaseOffload();
  setenv("TIDESENSE_US3NET_TDMA","1",1);
  mapped.aligned=false;
  fail_flush=false;
  interrupt_wait=true;
  activation[0]=0;
  assert(offload_bilinear(a,mapped,nullptr));
  mapped.toTpu();
  assert(activation[0]==72.f && dma_waits==2 && tensor_flushes==2 && sdk_flushes==2);
  b.shape={1,1,26,40};
  activation[0]=99.f;
  assert(offload_bilinear(mapped,b,nullptr));
  assert(mem.input[0]==99.f && dma_waits==3 && tensor_flushes==3);
  // Hardware timeout is returned only after the driver resets the engine.
  completion=-ETIMEDOUT;
  assert(offload_bilinear(a,mapped,nullptr));
  assert(activation[0]==72.f && dma_waits==4 && tensor_flushes==4 && dma_closed==1);
  releaseOffload();
  fail_submit=true;
  activation[0]=0;
  assert(offload_bilinear(a,mapped,nullptr));
  assert(activation[0]==72.f && dma_waits==4 && tensor_flushes==5 && dma_closed==2);
  releaseOffload();
  features=US3_FEATURE_IO;
  fail_submit=false;
  completion=0;
  setenv("TIDESENSE_US3NET_TDMA","0",1);
  assert(offload_bilinear(a,mapped,nullptr));
  releaseOffload();
  assert(dma_waits==4 && dma_closed==2 && tensor_flushes==6);
  unsetenv("TIDESENSE_US3NET_TDMA");
  // A successful feature negotiation enables TDMA by default. A rejected
  // completion falls back to memcpy and disables TDMA until restart.
  wrong_seq=true;
  assert(offload_bilinear(a,mapped,nullptr));
  assert(offload_bilinear(a,mapped,nullptr));
  assert(dma_waits==5 && dma_closed==3 && tensor_flushes==8);
  releaseOffload();
  wrong_seq=false;
  fail_wait=true;
  assert(offload_bilinear(a,mapped,nullptr));
  assert(dma_waits==6 && dma_closed==4 && tensor_flushes==9);
  releaseOffload();
  fail_wait=false;
  // Both images alias the tensor scratch, while calibration survives all
  // requests on this session. A new network may reuse the same host pointers.
  static uint32_t packed[2][US3_PIXELS];
  static uint8_t valid[2][US3_PIXELS];
  static us3_entry lut[US3_LUT_LAST-US3_LUT_FIRST+1];
  static float disp[US3_PIXELS];
  static uint16_t depth[US3_PIXELS];
  ImageTables tables{1,{packed[0],packed[1]},{valid[1],valid[0]},lut,8123.5};
  packed[0][0]=29;valid[1][US3_PIXELS-1]=255;lut[0]={3,1,2,0};
  disp[US3_PIXELS-1]=16.f;
  auto* buf=beginImages(tables);
  assert(buf==&mem && !imageOffloadActive() && !tensorDmaActive());
  assert(buf->valid[0][US3_PIXELS-1]==255 && buf->packed[0][0]==29);
  assert(buf->lut[0].mm==3 && buf->scale==8123.5 && table_uploads==1);
  buf->reduced[1][US3_PIXELS-1]=47;buf->reduced[0][0]=17;
  assert(rectifyImages() && buf->rectified[0][0]==17 && buf->rectified[1][US3_PIXELS-1]==92);
  assert(offload_bilinear(a,mapped,nullptr) && tensorDmaActive());
  assert(convertDepth(disp,depth) && depth[0]==1032 && depth[US3_PIXELS-1]==75);
  assert(imageOffloadActive());
  assert(beginImages(tables)==buf && table_uploads==1);
  tables.id=2;packed[0][0]=81;
  assert(beginImages(tables)==buf && buf->packed[0][0]==81 && table_uploads==2);
  tables.id=3;reject_tables=true;
  assert(!beginImages(tables) && !imageOffloadActive() && !tensorDmaActive());
  assert(!rectifyImages() && !convertDepth(disp,depth));
  releaseOffload();
  reject_tables=false;
  assert(beginImages(tables));
  timeout=true;
  depth[0]=42;
  assert(!convertDepth(disp,depth) && depth[0]==42 && !beginImages(tables));
  mem.control.done=mem.control.sequence;
  releaseOffload();
  assert(allocations==released);
  timeout=false;
  features=0;
  b.shape=mapped.shape;
  assert(!beginImages(tables) && !rectifyImages() && !convertDepth(disp,depth));
  assert(offload_bilinear(a,b,nullptr) && !imageOffloadActive());
  releaseOffload();
  timeout=true;
  assert(!offload_bilinear(a,b,nullptr));
  releaseOffload();
  assert(allocations==released+1);
  puts("session PASS");
}
