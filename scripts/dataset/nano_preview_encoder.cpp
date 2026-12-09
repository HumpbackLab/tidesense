#include "preview_encoder.hpp"

#include <algorithm>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <jpeglib.h>

struct PreviewEncoder::Impl {
 jpeg_compress_struct jpeg{};
 jpeg_error_mgr error{};
 std::jmp_buf failure;
 unsigned output_width,output_height;
 unsigned char* data=nullptr;
 unsigned long length=0;
 std::vector<uint8_t> row;

 Impl(unsigned width,unsigned height)
  :output_width(std::min(width,640u)),output_height((height*output_width/width+1)&~1u),row(output_width) {
  jpeg.err=jpeg_std_error(&error);
  jpeg.client_data=this;
  error.error_exit=[](j_common_ptr compressor) {
   std::longjmp(static_cast<Impl*>(compressor->client_data)->failure,1);
  };
 }

 ~Impl() {
  jpeg_destroy_compress(&jpeg);
  std::free(data);
 }

 std::vector<uint8_t> encode(const cv::Mat& image) {
  if (image.empty() || image.type()!=CV_8UC1) throw std::runtime_error("Expected a mono8 preview frame");
  if (setjmp(failure)) {
   jpeg_destroy_compress(&jpeg);
   throw std::runtime_error("Cannot encode Nano preview JPEG");
  }
  if (!jpeg.mem) jpeg_create_compress(&jpeg);
  std::free(data);
  data=nullptr;
  length=0;
  jpeg_mem_dest(&jpeg,&data,&length);
  jpeg.image_width=output_width;
  jpeg.image_height=output_height;
  jpeg.input_components=1;
  jpeg.in_color_space=JCS_GRAYSCALE;
  jpeg_set_defaults(&jpeg);
  jpeg_set_quality(&jpeg,75,TRUE);
  jpeg_start_compress(&jpeg,TRUE);
  while (jpeg.next_scanline<output_height) {
   const auto* source=image.ptr(jpeg.next_scanline*unsigned(image.rows)/output_height);
   JSAMPROW scanline=const_cast<JSAMPLE*>(source);
   if (unsigned(image.cols)!=output_width) {
    for (unsigned x=0;x<output_width;++x) row[x]=source[x*unsigned(image.cols)/output_width];
    scanline=row.data();
   }
   jpeg_write_scanlines(&jpeg,&scanline,1);
  }
  jpeg_finish_compress(&jpeg);
  return {data,data+length};
 }
};

PreviewEncoder::PreviewEncoder(unsigned width,unsigned height):impl_(new Impl(width,height)){}
PreviewEncoder::~PreviewEncoder()=default;
std::vector<uint8_t> PreviewEncoder::encode(const LivePair& pair){return impl_->encode(pair.left);}
unsigned PreviewEncoder::width() const{return impl_->output_width;}
unsigned PreviewEncoder::height() const{return impl_->output_height;}
