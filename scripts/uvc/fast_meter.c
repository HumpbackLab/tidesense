/* Single left OV9281, cropped RAW8, without stereo pairing or JPEG encoding. */
#define _GNU_SOURCE
#include "tidesense.h"
#include "sample_comm.h"
#include "ov9281_cmos_ex.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/iio/events.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BUFFERS 8U
static unsigned height = 32, vts = 110;
/* The SDK's default single-camera PQ file belongs to OV04A10. RAW metering
 * neither needs nor accepts unrelated ISP geometry or automatic controls. */
CVI_S32 __wrap_SAMPLE_COMM_BIN_ReadParaFrombin(void) { return CVI_SUCCESS; }
static void diagnostics(void) {
 const char *paths[] = {"/proc/cvitek/vi", "/proc/cvitek/vi_dbg", "/proc/mipi-rx"};
 for (unsigned i = 0; i < sizeof(paths)/sizeof(paths[0]); ++i) {
  FILE *f = fopen(paths[i], "r"); if (!f) continue;
  fprintf(stderr, "\n%s\n", paths[i]);
  char buffer[4096]; size_t n;
  while ((n = fread(buffer, 1, sizeof(buffer), f))) fwrite(buffer, 1, n, stderr);
  fclose(f);
 }
}
static CVI_S32 (*sensor_registers)(VI_PIPE, ISP_SNS_SYNC_INFO_S *);
static void idle_sensor(VI_PIPE pipe) { (void)pipe; }
static CVI_S32 small_registers(VI_PIPE pipe, ISP_SNS_SYNC_INFO_S *info) {
 CVI_S32 rc = sensor_registers(pipe, info);
 if (!rc) {
  info->ispCfg.img_size[0].stSnsSize.u32Width = 640;
  info->ispCfg.img_size[0].stSnsSize.u32Height = height;
  info->ispCfg.img_size[0].stWndRect.u32Width = 640;
  info->ispCfg.img_size[0].stWndRect.u32Height = height;
  info->ispCfg.img_size[0].stMaxSize.u32Width = 640;
  info->ispCfg.img_size[0].stMaxSize.u32Height = height;
  if (pipe == 1) {
   info->snsCfg.need_update = CVI_FALSE;
   for (unsigned i = 0; i < info->snsCfg.u32RegNum; ++i)
    info->snsCfg.astI2cData[i].bUpdate = CVI_FALSE;
  }
 }
 return rc;
}
CVI_S32 __real_CVI_ISP_SensorRegCallBack(VI_PIPE pipe, ISP_SNS_ATTR_INFO_S *attr, ISP_SENSOR_REGISTER_S *callbacks);
CVI_S32 __wrap_CVI_ISP_SensorRegCallBack(VI_PIPE pipe, ISP_SNS_ATTR_INFO_S *attr, ISP_SENSOR_REGISTER_S *callbacks) {
 ISP_SENSOR_REGISTER_S small = *callbacks;
 sensor_registers = small.stSnsExp.pfn_cmos_get_sns_reg_info;
 small.stSnsExp.pfn_cmos_get_sns_reg_info = small_registers;
 if (pipe == 1) small.stSnsExp.pfn_cmos_sensor_init = idle_sensor;
 return __real_CVI_ISP_SensorRegCallBack(pipe, attr, &small);
}
static volatile sig_atomic_t stopped;
static void stop(int sig) { (void)sig; stopped = 1; }
static uint64_t now_ns(void) {
 struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
 return (uint64_t)t.tv_sec * 1000000000ULL + t.tv_nsec;
}
CVI_S32 __real_CVI_VI_SetDevAttr(VI_DEV dev, const VI_DEV_ATTR_S *attr);
CVI_S32 __wrap_CVI_VI_SetDevAttr(VI_DEV dev, const VI_DEV_ATTR_S *attr) {
 VI_DEV_ATTR_S small = *attr;
 small.stSize.u32Width = 640; small.stSize.u32Height = height;
 small.snrFps = 80000000U / (728 * vts);
 return __real_CVI_VI_SetDevAttr(dev, &small);
}
CVI_S32 __real_CVI_MIPI_SetMipiAttr(CVI_S32 pipe, const CVI_VOID *attr);
CVI_S32 __wrap_CVI_MIPI_SetMipiAttr(CVI_S32 pipe, const CVI_VOID *attr) {
 SNS_COMBO_DEV_ATTR_S small = *(const SNS_COMBO_DEV_ATTR_S *)attr;
 small.img_size.width = 640; small.img_size.height = height;
 return __real_CVI_MIPI_SetMipiAttr(pipe, &small);
}
CVI_S32 __real_CVI_VI_SetChnAttr(VI_PIPE pipe, VI_CHN chn, VI_CHN_ATTR_S *attr);
CVI_S32 __wrap_CVI_VI_SetChnAttr(VI_PIPE pipe, VI_CHN chn, VI_CHN_ATTR_S *attr) {
 VI_CHN_ATTR_S small = *attr;
 small.stSize.u32Width = 640; small.stSize.u32Height = height;
 small.u32Depth = 3;
 return __real_CVI_VI_SetChnAttr(pipe, chn, &small);
}
static int reg16(int reg, unsigned value) {
 return ov9281_write_register(0, reg, value >> 8) ||
        ov9281_write_register(0, reg + 1, value & 255);
}
static int input_event(char *enable, size_t capacity) {
 glob_t paths = {0}; int result = -1;
 if (glob("/sys/bus/iio/devices/iio:device*/events/in_count0_change_rising_en", 0, NULL, &paths)) return -1;
 for (size_t i = 0; i < paths.gl_pathc; ++i) {
  char name[512], device[64];
  const char *start = strstr(paths.gl_pathv[i], "iio:device");
  if (!start) continue;
  snprintf(name, sizeof(name), "/sys/bus/iio/devices/%.*s/name", (int)strcspn(start, "/"), start);
  FILE *f = fopen(name, "r"); char sensor[64] = {0};
  if (f) { if (fscanf(f, "%63s", sensor) != 1) sensor[0] = 0; fclose(f); }
  if (strcmp(sensor, "sc7u22")) continue;
  snprintf(enable, capacity, "%s", paths.gl_pathv[i]);
  snprintf(device, sizeof(device), "/dev/%.*s", (int)strcspn(start, "/"), start);
  int fd = open(device, O_RDONLY | O_CLOEXEC);
  if (fd >= 0) {
   if (ioctl(fd, IIO_GET_EVENT_FD_IOCTL, &result)) result = -1;
   close(fd);
  }
  break;
 }
 globfree(&paths);
 if (result >= 0 && fcntl(result, F_SETFL, O_NONBLOCK)) { close(result); result = -1; }
 return result;
}
static int set_event(const char *path, int value) {
 FILE *f = fopen(path, "w"); if (!f) return -1;
 int ok = fprintf(f, "%d\n", value) > 0;
 return fclose(f) || !ok ? -1 : 0;
}
static int require_idle_input(const char *path) {
 char output[512]; snprintf(output, sizeof(output), "%s", path);
 char *suffix = strstr(output, "/events/"); if (!suffix) return -1;
 snprintf(suffix, sizeof(output) - (size_t)(suffix-output), "/fsin_enable");
 const char *paths[] = {path, output};
 for (unsigned i=0; i<2; ++i) {
  int value=-1; FILE *f=fopen(paths[i], "r"); if (!f) return -1;
  int ok=fscanf(f, "%d", &value)==1; fclose(f);
  if (!ok || value) return -1;
 }
 return 0;
}
static void measure(struct ts_phase_sample *s, const uint8_t *data, unsigned stride) {
 for (unsigned r = 0; r < 3; ++r) for (unsigned c = 0; c < 4; ++c) {
  unsigned sum = 0, clipped = 0, count = 0;
  for (unsigned y = (50 + 100*r)*height/400; y < (146 + 100*r)*height/400; ++y)
   for (unsigned x = 56 + 136*c; x < 176 + 136*c; x += 4) {
    unsigned offset = x/2*3 + x%2;
    unsigned value = data[y*stride + offset];
    sum += value; clipped += value >= 250; ++count;
   }
  s->luma[4*r+c] = sum*100/count;
  s->clipped[4*r+c] = clipped*1000/count;
 }
}
int main(int argc, char **argv) {
 if (argc < 3 || argc > 6) {
  fprintf(stderr, "Usage: %s OUTPUT.bin FRAMES [VTS=110 [HEIGHT=32 [EXPOSURE_LINES=54]]]\n", argv[0]); return 2;
 }
 unsigned frames = (unsigned)strtoul(argv[2], NULL, 10);
 if (argc > 3) vts = (unsigned)strtoul(argv[3], NULL, 10);
 if (argc > 4) height = (unsigned)strtoul(argv[4], NULL, 10);
 if (height < 16 || height > 400 || height%2 || vts < height+25 || vts > 523 || !frames || frames > 8000) return 2;
 unsigned exposure_lines = vts-25 < 54 ? vts-25 : 54;
 if (argc > 5) exposure_lines = (unsigned)strtoul(argv[5], NULL, 10);
 if (exposure_lines < 4 || exposure_lines > vts-25) return 2;
 int rc = 1, sys = 0, vi_started = 0, raw_started = 0, event = -1, event_enabled = 0;
 int lock = -1, event_lock = 0; char event_path[512] = {0};
 SAMPLE_VI_CONFIG_S vi = {0};
 VB_POOL pool = VB_INVALID_POOLID; unsigned allocated = 0;
 VB_BLK blocks[BUFFERS] = {0}; CVI_U64 address[BUFFERS] = {0}; void *mapping[BUFFERS] = {0};
 unsigned stride = ALIGN(640*3/2, DEFAULT_ALIGN), length = stride*height;
 FILE *out = NULL;
 signal(SIGINT, stop); signal(SIGTERM, stop);
#define TRY(call) do { int e_ = (call); if (e_) { fprintf(stderr, "fast meter: %s failed (%#x)\n", #call, e_); goto done; } } while (0)
 lock = open("/run/tidesense-camera.lock", O_RDWR|O_CREAT|O_CLOEXEC, 0600);
 if (lock < 0 || flock(lock, LOCK_EX|LOCK_NB)) { perror("camera ownership"); goto done; }
 FILE *module = fopen("/sys/module/cv181x_vi/parameters/tidesense_fe_only", "r");
 int fe_only = module ? fgetc(module) : 0;
 if (module) fclose(module);
 if (fe_only != 'Y') { fprintf(stderr, "fast meter: load the RAW front-end VI module first\n"); goto done; }
 if (mkdir("/run/tidesense-fsin.lock", 0700)) { perror("FSIN ownership"); goto done; }
 event_lock = 1;
 event = input_event(event_path, sizeof(event_path));
 if (event < 0) { perror("FSIN input"); goto done; }
 if (require_idle_input(event_path)) { fprintf(stderr, "fast meter: FSIN input/output is already in use\n"); goto done; }
 TRY(set_event(event_path, 1)); event_enabled = 1;
 TRY(rmdir("/run/tidesense-fsin.lock")); event_lock = 0;
 SAMPLE_INI_CFG_S ini = {0};
 ini.enSource = VI_PIPE_FRAME_SOURCE_DEV; ini.devNum = 2;
 ini.enSnsType[0] = OV_OV9281_MIPI_400P_210FPS_8BIT;
 ini.enWDRMode[0] = WDR_MODE_NONE; ini.s32BusId[0] = 2;
 ini.s32SnsI2cAddr[0] = 0x10; ini.MipiDev[0] = 0; ini.u8HwSync[0] = OV9281_SYNC_MASTER;
 const CVI_S16 lanes[] = {0, 1, 2, -1, -1}; memcpy(ini.as16LaneId[0], lanes, sizeof(lanes));
 ini.enSnsType[1] = ini.enSnsType[0]; ini.enWDRMode[1] = WDR_MODE_NONE;
 ini.s32BusId[1] = 2; ini.s32SnsI2cAddr[1] = 0x60; ini.MipiDev[1] = 1;
 ini.u8HwSync[1] = OV9281_SYNC_SLAVE;
 const CVI_S16 right_lanes[] = {3, 4, -1, -1, -1};
 memcpy(ini.as16LaneId[1], right_lanes, sizeof(right_lanes));
 /* Reserve the board's two-device FE topology. The right sensor init and
  * all of its scheduled I2C writes are disabled by small_registers(). */
 TRY(CVI_VI_SetDevNum(2)); TRY(SAMPLE_COMM_VI_IniToViCfg(&ini, &vi));
 vi.astViInfo[0].stChnInfo.enCompressMode = COMPRESS_MODE_NONE;
 vi.astViInfo[0].stChnInfo.enPixFormat = PIXEL_FORMAT_YUV_PLANAR_420;
 VB_CONFIG_S vb = {0}; vb.u32MaxPoolCnt = 1;
 vb.astCommPool[0].u32BlkSize = COMMON_GetPicBufferSize(640,400,PIXEL_FORMAT_YUV_PLANAR_420,DATA_BITWIDTH_8,COMPRESS_MODE_NONE,DEFAULT_ALIGN);
 vb.astCommPool[0].u32BlkCnt = 6;
 sys = 1; TRY(SAMPLE_COMM_SYS_Init(&vb)); TRY(SAMPLE_PLAT_VI_INIT(&vi)); vi_started = 1;
 ov9281_standby(0);
 unsigned top = (800 - 2*height)/2;
 TRY(reg16(0x3802, top)); TRY(reg16(0x3806, top + 2*height + 15));
 TRY(reg16(0x380a, height)); TRY(reg16(0x380e, vts));
 TRY(ov9281_write_register(0, 0x3500, 0));
 TRY(ov9281_write_register(0, 0x3501, exposure_lines >> 4));
 TRY(ov9281_write_register(0, 0x3502, (exposure_lines & 15) << 4));
 TRY(ov9281_write_register(0, 0x3508, 0)); TRY(ov9281_write_register(0, 0x3509, 0x10));
 VB_POOL_CONFIG_S pc = {.u32BlkSize=length, .u32BlkCnt=BUFFERS};
 pool = CVI_VB_CreatePool(&pc); if (pool == VB_INVALID_POOLID) goto done;
 for (unsigned n=0; n<BUFFERS; ++n) {
  blocks[n] = CVI_VB_GetBlock(pool,length); if(blocks[n]==VB_INVALID_HANDLE) goto done;
  ++allocated; address[n]=CVI_VB_Handle2PhysAddr(blocks[n]);
  mapping[n]=CVI_SYS_MmapCache(address[n],length); if(!mapping[n]) goto done;
 }
 VI_SMOOTH_RAW_DUMP_INFO_S dump={0}; dump.ViPipe=0;dump.u8BlkCnt=BUFFERS;dump.phy_addr_list=address;
 dump.stCropRect.u32Width=640;dump.stCropRect.u32Height=height;
 TRY(CVI_VI_StartSmoothRawDump(&dump)); raw_started=1;
 /* Discard old-cadence events while the sensor is in standby. */
 struct iio_event_data ev; while(read(event,&ev,sizeof(ev))>0) {}
 ov9281_restart(0);
 out=fopen(argv[1],"wb"); if(!out) {perror(argv[1]);goto done;}
 uint64_t edges[256]={0},edge_count=0,last=0,first=0,gaps=0,deadline=now_ns()+3000000000ULL;
 unsigned delivered=0,warmup=40;
 uint64_t overall_deadline = now_ns() + (frames+40)*728ULL*vts*1000/80 + 5000000000ULL;
 while(delivered<frames && !stopped && now_ns() < overall_deadline) {
  VIDEO_FRAME_INFO_S f[2]; memset(f, 0, sizeof(f));
  int ret=CVI_VI_GetSmoothRawDump(0,f,200);
  while(read(event,&ev,sizeof(ev))==sizeof(ev)) edges[++edge_count%256]=(uint64_t)ev.timestamp;
  if(ret) {if(now_ns()>deadline){fprintf(stderr,"fast meter: no RAW frame for 3 seconds, FSIN edges=%llu\n",(unsigned long long)edge_count);diagnostics();goto done;}continue;}
  VIDEO_FRAME_S *frame=&f[0].stVFrame;
  unsigned n; for(n=0;n<allocated;++n) if(address[n]==frame->u64PhyAddr[0])break;
  if(n==allocated || frame->u32Stride[0]!=stride || frame->u32Length[0]!=length) {
   fprintf(stderr,"fast meter: invalid RAW layout %ux%u stride=%u length=%u\n",frame->u32Width,frame->u32Height,frame->u32Stride[0],frame->u32Length[0]);
   CVI_VI_PutSmoothRawDump(0,f);goto done;
  }
  uint64_t period=728ULL*vts*1000/80, stamp=0;
  if (frame->u64PTS) {
   uint64_t limit=frame->u64PTS*1000-period/4;
   for(unsigned k=0;k<256 && k<edge_count;++k) {
    uint64_t candidate=edges[(edge_count-k)%256];if(candidate<=limit){stamp=candidate;break;}
   }
  }
  if(warmup) --warmup;
  else if(stamp>last && stamp && frame->u64PTS*1000-stamp<period*3/2) {
   TRY(CVI_SYS_IonInvalidateCache(address[n],mapping[n],length));
   struct ts_phase_sample sample={.stamp_ns=stamp};measure(&sample,mapping[n],stride);
   if(fwrite(&sample,sizeof(sample),1,out)!=1){CVI_VI_PutSmoothRawDump(0,f);goto done;}
   if(!first)first=stamp;
   if(last && stamp-last>period*3/2)gaps+=(stamp-last+period/2)/period-1;
   last=stamp;++delivered;
  }
  TRY(CVI_VI_PutSmoothRawDump(0,f));deadline=now_ns()+3000000000ULL;
 }
 fprintf(stderr,"fast meter: camera=left size=640x%u vts=%u frames=%u fps=%.6f gaps=%llu\n",height,vts,delivered,last>first?(delivered-1)*1e9/(last-first):0,(unsigned long long)gaps);
 rc=delivered==frames?0:1;
done:
 if(out && fclose(out))rc=1;
 if(raw_started){VI_SMOOTH_RAW_DUMP_INFO_S d={.ViPipe=0};CVI_VI_StopSmoothRawDump(&d);}
 if(vi_started){ov9281_standby(0);SAMPLE_COMM_VI_DestroyIsp(&vi);SAMPLE_COMM_VI_DestroyVi(&vi);}
 if(event_enabled)set_event(event_path,0);
 if(event_lock)rmdir("/run/tidesense-fsin.lock");
 if(event>=0)close(event);
 for(unsigned n=0;n<allocated;++n){if(mapping[n])CVI_SYS_Munmap(mapping[n],length);CVI_VB_ReleaseBlock(blocks[n]);}
 if(pool!=VB_INVALID_POOLID)CVI_VB_DestroyPool(pool);
 if(sys)SAMPLE_COMM_SYS_Exit();
 if(lock>=0)close(lock);
 return rc;
}
