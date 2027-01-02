// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <linux/cvi_tpu_ioctl.h>
#include <cvi_sys.h>
#include <runtime/neuron.hpp>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
// A53 submits a synchronous global-to-global copy on the same Linux TPU
// queue used by cviruntime. C906 only ever sees its own staging buffer.
struct TensorDma {
  int fd=-1;
  uint32_t sequence=0,copies=0;

  void enable(bool image_io) {
    const char* opt=std::getenv("TIDESENSE_US3NET_TDMA");
    if (opt ? std::strcmp(opt,"1")!=0 : !image_io) return;
    fd=open("/dev/cvi-tpu0",O_RDWR|O_DSYNC|O_CLOEXEC);
    if (fd<0) std::perror("US3Net TDMA unavailable, using memcpy");
  }
  ~TensorDma() {
    if (fd>=0) close(fd);
    if (sequence) std::fprintf(stderr,"US3Net TDMA copies=%u\n",copies);
  }
  static bool mapped(cvi::runtime::Neuron& tensor,size_t bytes) {
    const uint64_t p=tensor.paddr();
    return p>=0x80000000u && p<=0x8ff40000u-bytes && tensor.sys_mem() &&
           !((p|bytes|reinterpret_cast<uintptr_t>(tensor.sys_mem()))&63u) &&
           !tensor.aligned && tensor.size()==bytes;
  }
  bool eligible(cvi::runtime::Neuron& tensor,size_t bytes) const {
    // Kernel submission dominates small tensors.
    return fd>=0 && bytes>=32768 && mapped(tensor,bytes);
  }
  bool copy(uint64_t dst,uint64_t src,uint32_t bytes) {
    // CVI_SYS_TDMACopy ignores both ioctl return codes. Use its underlying
    // UAPI so interrupted waits resume before either buffer is reused.
    cvi_tdma_copy_arg cmd{};
    cmd.paddr_dst=dst;
    cmd.paddr_src=src;
    cmd.leng_bytes=bytes;
    if (!++sequence) ++sequence;
    cmd.seq_no=sequence;
    cvi_tdma_wait_arg wait{sequence,-1};
    int rc=ioctl(fd,CVITPU_SUBMIT_PIO,&cmd);
    if (!rc) {
      // SG2002 WAIT_PIO consumes the completion by thread and sequence.
      // EINTR leaves it pending; EINVAL is only returned after done_list
      // matched. Hardware timeouts reset the engine before wait.ret.
      do { rc=ioctl(fd,CVITPU_WAIT_PIO,&wait); } while (rc<0 && errno==EINTR);
      if (!rc && wait.seq_no==sequence && !wait.ret) {
        ++copies;
        return true;
      }
    }
    std::fprintf(stderr,"US3Net TDMA seq=%u got=%u ioctl=%d errno=%d result=%d, using memcpy\n",
                 sequence,wait.seq_no,rc,rc<0 ? errno : 0,wait.ret);
    close(fd);
    fd=-1;
    return false;
  }
  bool stage(cvi::runtime::Neuron& src,uint64_t dst,size_t bytes) {
    // CpuRoutine::run has already made TPU outputs CPU-readable. Flush in
    // case the producer was a CPU op with dirty lines in this mapped view.
    return eligible(src,bytes) &&
           !CVI_SYS_IonFlushCache(src.paddr(),src.sys_mem(),bytes) &&
           copy(dst,src.paddr(),bytes);
  }
};
} // namespace
