#include "tide_cam_recording.hpp"
struct TidePreviewEncoder::Impl {unsigned width,height;};
TidePreviewEncoder::TidePreviewEncoder(unsigned w,unsigned h):impl_(new Impl{2*w,h}){}
TidePreviewEncoder::~TidePreviewEncoder()=default;
tide_cam_mode TidePreviewEncoder::outputMode(unsigned w,unsigned h,unsigned n) {
 return {n*w,h,TIDE_CAM_MONO8};
}
std::vector<uint8_t> TidePreviewEncoder::encode(const TidePreviewFrame& frame) {
 // Deliberately incompressible payload fills socket buffers for slow readers.
 std::vector<uint8_t> bytes(256*1024,uint8_t(frame.sequence));
 bytes[0]=0xff;bytes[1]=0xd8;bytes[bytes.size()-2]=0xff;bytes.back()=0xd9;
 return bytes;
}
