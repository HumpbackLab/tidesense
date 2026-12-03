/* UVC-only exposure policy for the 50 fps OV9281 modes. */
#include "stereo_exposure.h"
#include "tidesense.h"
#include "sample_comm.h"
#include "cvi_ae.h"
#include "ov9281_cmos_ex.h"

static bool enabled, shared_ae;
static VI_PIPE master_pipe;
static CVI_S32 (*get_sensor_regs[2])(VI_PIPE, ISP_SNS_SYNC_INFO_S *);

void ts_stereo_exposure_setup(unsigned master, bool automatic)
{
 enabled = true;
 master_pipe = master;
 shared_ae = automatic;
}

CVI_S32 __real_CVI_ISP_SetExposureAttr(VI_PIPE pipe, const ISP_EXPOSURE_ATTR_S *attr);
CVI_S32 __wrap_CVI_ISP_SetExposureAttr(VI_PIPE pipe, const ISP_EXPOSURE_ATTR_S *attr)
{
 if (!enabled) return __real_CVI_ISP_SetExposureAttr(pipe, attr);
 ISP_EXPOSURE_ATTR_S fixed = *attr;
 fixed.stManual.enGainType = AE_TYPE_GAIN;
 fixed.stManual.enAGainOpType = OP_TYPE_MANUAL;
 fixed.stManual.enDGainOpType = OP_TYPE_MANUAL;
 fixed.stManual.enISPDGainOpType = OP_TYPE_MANUAL;
 fixed.stManual.u32AGain = TS_GAIN_ONE_Q10;
 fixed.stManual.u32DGain = TS_GAIN_ONE_Q10;
 fixed.stManual.u32ISPDGain = TS_GAIN_ONE_Q10;
 return __real_CVI_ISP_SetExposureAttr(pipe, &fixed);
}

int ts_stereo_exposure_start(void)
{
 ISP_EXPOSURE_ATTR_S ae;
 if (CVI_ISP_GetExposureAttr(master_pipe, &ae)) return -1;
 ae.enOpType = OP_TYPE_AUTO;
 ae.stAuto.enAEMode = AE_MODE_FIX_FRAME_RATE;
 ae.stAuto.stExpTimeRange.u32Max = 19000;
 ae.stAuto.stAntiflicker.bEnable = CVI_TRUE;
 ae.stAuto.stAntiflicker.enFrequency = AE_FREQUENCE_50HZ;
 ae.stAuto.stAntiflicker.enMode = ISP_ANTIFLICKER_AUTO_MODE;
 /* Keep both pipelines at unity ISP/sensor digital gain. The master AE
  * controls the common sensor shutter and analog gain only. */
 ae.stAuto.stDGainRange = (ISP_AE_RANGE_S){TS_GAIN_ONE_Q10, TS_GAIN_ONE_Q10};
 ae.stAuto.stISPDGainRange = (ISP_AE_RANGE_S){TS_GAIN_ONE_Q10, TS_GAIN_ONE_Q10};
 return __real_CVI_ISP_SetExposureAttr(master_pipe, &ae);
}

static bool exposure_register(CVI_U32 address)
{
 return (address >= 0x3500 && address <= 0x3502) || address == 0x3508 || address == 0x3509;
}

static CVI_S32 stereo_sensor_regs(VI_PIPE pipe, ISP_SNS_SYNC_INFO_S *sync)
{
 CVI_S32 rc = get_sensor_regs[pipe](pipe, sync);
 if (rc) return rc;
 ISP_SNS_REGS_INFO_S *cfg = &sync->snsCfg;
 CVI_U32 count = cfg->u32RegNum;
 bool changed = false;
 for (CVI_U32 i = 0; i < count; ++i) {
  ISP_I2C_DATA_S *reg = &cfg->astI2cData[i];
  if (!exposure_register(reg->u32RegAddr)) continue;
  if (pipe == master_pipe) {
   changed |= reg->bUpdate;
  } else {
   reg->bUpdate = CVI_FALSE;
   reg->bvblankUpdate = CVI_FALSE;
  }
 }
 if (!changed) return CVI_SUCCESS;

 /* Keep all bytes of a stereo exposure update on one frame schedule. */
 for (CVI_U32 i = 0; i < count; ++i) {
  ISP_I2C_DATA_S *reg = &cfg->astI2cData[i];
  if (!exposure_register(reg->u32RegAddr)) continue;
  if (cfg->u32RegNum == ISP_MAX_SNS_REGS) return CVI_FAILURE;
  reg->bUpdate = CVI_TRUE;
  ISP_I2C_DATA_S *peer = &cfg->astI2cData[cfg->u32RegNum++];
  *peer = *reg;
  peer->u8DevAddr = ov9281_i2c_addr[1 - master_pipe];
 }
 return CVI_SUCCESS;
}

CVI_S32 __real_CVI_ISP_SensorRegCallBack(VI_PIPE pipe, ISP_SNS_ATTR_INFO_S *attr,
                                      ISP_SENSOR_REGISTER_S *registration);
CVI_S32 __wrap_CVI_ISP_SensorRegCallBack(VI_PIPE pipe, ISP_SNS_ATTR_INFO_S *attr,
                                      ISP_SENSOR_REGISTER_S *registration)
{
 if (!shared_ae || pipe < 0 || pipe > 1)
  return __real_CVI_ISP_SensorRegCallBack(pipe, attr, registration);
 ISP_SENSOR_REGISTER_S stereo = *registration;
 get_sensor_regs[pipe] = stereo.stSnsExp.pfn_cmos_get_sns_reg_info;
 if (!get_sensor_regs[pipe]) return CVI_FAILURE;
 stereo.stSnsExp.pfn_cmos_get_sns_reg_info = stereo_sensor_regs;
 return __real_CVI_ISP_SensorRegCallBack(pipe, attr, &stereo);
}
