#include "tide_cam_recording.hpp"

#include "ot_buffer.h"
#include "ot_defines.h"
#include "sdk_module_init.h"
#include "ss_mpi_sys_mem.h"
#include "ss_mpi_vb.h"
#include "ss_mpi_venc.h"

#include <array>
#include <cmath>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace {
#ifdef TIDE_CAM_CV610_RAW_PREVIEW
// Match the Nano IVE preview curve without modifying the recorded linear pixels.
const auto displayLuma = [] {
    std::array<uint8_t, 256> lut{};
    for (unsigned i = 17; i < lut.size(); ++i) {
        const double linear = (i - 16) / 239.0;
        const double srgb = 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
        lut[i] = static_cast<uint8_t>(std::lround(255 * srgb));
    }
    return lut;
}();
#endif

void check(td_s32 status, const char* operation)
{
    if (status == TD_SUCCESS) return;
    std::ostringstream message;
    message << operation << " failed: 0x" << std::hex << unsigned(status);
    throw std::runtime_error(message.str());
}

td_s32 initVenc() { return ot_venc_mod_init(OT_VENC_MAX_CHN_NUM); }

const struct Module {
    const char* name;
    td_s32 (*init)();
    void (*exit)();
} modules[] = {
    {"ot_chnl_mod_init", ot_chnl_mod_init, ot_chnl_mod_exit},
    {"ot_venc_mod_init", initVenc, ot_venc_mod_exit},
    {"ot_jpege_mod_init", ot_jpege_mod_init, ot_jpege_mod_exit},
    {"ot_rc_mod_init", ot_rc_mod_init, ot_rc_mod_exit},
};
}

struct TidePreviewEncoder::Impl {
    const unsigned input_width, input_height;
    unsigned module_count = 0;
    ot_venc_chn channel = -1;
    bool started = false;
    ot_vb_pool pool = OT_VB_INVALID_POOL_ID;
    ot_vb_blk block = OT_VB_INVALID_HANDLE;
    ot_vb_calc_cfg layout{};
    ot_video_frame_info input{};
    uint8_t* mapped = nullptr;

    Impl(unsigned width, unsigned height) : input_width(width), input_height(height)
    {
        try {
            for (; module_count < sizeof(modules)/sizeof(*modules); ++module_count)
                check(modules[module_count].init(), modules[module_count].name);
            const auto mode = TidePreviewEncoder::outputMode(width, height, 1);
            ot_pic_buf_attr picture{};
            picture.width = mode.width;
            picture.height = mode.height;
            picture.pixel_format = OT_PIXEL_FORMAT_YUV_400;
            picture.bit_width = OT_DATA_BIT_WIDTH_8;
            picture.video_format = OT_VIDEO_FORMAT_LINEAR;
            picture.compress_mode = OT_COMPRESS_MODE_NONE;
            ot_common_get_pic_buf_cfg(&picture, &layout);
            ot_vb_pool_cfg pool_config{};
            pool_config.blk_size = layout.vb_size;
            pool_config.blk_cnt = 1;
            pool = ss_mpi_vb_create_pool(&pool_config);
            if (pool == OT_VB_INVALID_POOL_ID)
                throw std::runtime_error("Cannot allocate JPEG input pool");
            block = ss_mpi_vb_get_blk(pool, layout.vb_size, nullptr);
            if (block == OT_VB_INVALID_HANDLE)
                throw std::runtime_error("Cannot allocate JPEG input block");
            auto& frame = input.video_frame;
            input.mod_id = OT_ID_VB;
            input.pool_id = pool;
            frame.width = mode.width;
            frame.height = mode.height;
            frame.field = OT_VIDEO_FIELD_FRAME;
            frame.pixel_format = picture.pixel_format;
            frame.video_format = picture.video_format;
            frame.compress_mode = picture.compress_mode;
            frame.dynamic_range = OT_DYNAMIC_RANGE_SDR8;
            frame.color_gamut = OT_COLOR_GAMUT_BT601;
            frame.stride[0] = layout.main_stride;
            frame.phys_addr[0] = ss_mpi_vb_handle_to_phys_addr(block);
            if (!frame.phys_addr[0])
                throw std::runtime_error("Cannot address JPEG input block");
            mapped = static_cast<uint8_t*>(ss_mpi_sys_mmap_cached(frame.phys_addr[0], layout.vb_size));
            if (!mapped)
                throw std::runtime_error("Cannot map JPEG input block");
            frame.virt_addr[0] = mapped;
            std::memset(mapped, 128, layout.vb_size);

            ot_venc_chn_attr attr{};
            attr.venc_attr.type = OT_PT_JPEG;
            attr.venc_attr.max_pic_width = attr.venc_attr.pic_width = mode.width;
            attr.venc_attr.max_pic_height = attr.venc_attr.pic_height = mode.height;
            attr.venc_attr.buf_size = mode.width * mode.height * 2;
            attr.venc_attr.is_by_frame = TD_TRUE;
            attr.venc_attr.jpeg_attr.recv_mode = OT_VENC_PIC_RECV_SINGLE;
            for (ot_venc_chn id = 0; id < OT_VENC_MAX_CHN_NUM; ++id) {
                const auto result = ss_mpi_venc_create_chn(id, &attr);
                if (result == OT_ERR_VENC_EXIST) continue;
                check(result, "ss_mpi_venc_create_chn");
                channel = id;
                break;
            }
            if (channel < 0)
                throw std::runtime_error("No JPEG encoder channel available");
            check(ss_mpi_venc_set_jpeg_enc_mode(channel, OT_VENC_JPEG_ENC_ALL), "ss_mpi_venc_set_jpeg_enc_mode");
            ot_venc_jpeg_param jpeg{};
            check(ss_mpi_venc_get_jpeg_param(channel, &jpeg), "ss_mpi_venc_get_jpeg_param");
            jpeg.qfactor = 90;
            check(ss_mpi_venc_set_jpeg_param(channel, &jpeg), "ss_mpi_venc_set_jpeg_param");
            ot_venc_start_param start{};
            start.recv_pic_num = -1;
            check(ss_mpi_venc_start_chn(channel, &start), "ss_mpi_venc_start_chn");
            started = true;
        } catch (...) {
            cleanup();
            throw;
        }
    }

    ~Impl() { cleanup(); }

    void cleanup()
    {
        if (started) ss_mpi_venc_stop_chn(channel);
        if (channel >= 0) ss_mpi_venc_destroy_chn(channel);
        if (mapped) ss_mpi_sys_munmap(mapped, layout.vb_size);
        if (block != OT_VB_INVALID_HANDLE) ss_mpi_vb_release_blk(block);
        if (pool != OT_VB_INVALID_POOL_ID) ss_mpi_vb_destroy_pool(pool);
        while (module_count) modules[--module_count].exit();
    }

    std::vector<uint8_t> encode(const TidePreviewFrame& source)
    {
        const auto& plane = source.planes[0];
        auto& frame = input.video_frame;
        if (!plane.data || source.width != input_width || source.height != input_height ||
            plane.stride < source.width)
            throw std::runtime_error("Invalid mono8 preview frame");
        for (unsigned y = 0; y < frame.height; ++y) {
            const auto* src = plane.data + (y*source.height/frame.height)*plane.stride;
            auto* dst = mapped + y*frame.stride[0];
#ifdef TIDE_CAM_CV610_RAW_PREVIEW
            if (frame.width == source.width) {
                for (unsigned x = 0; x < frame.width; ++x)
                    dst[x] = displayLuma[src[x]];
            } else {
                for (unsigned x = 0; x < frame.width; ++x)
                    dst[x] = displayLuma[src[x * source.width / frame.width]];
            }
#else
            if (frame.width == source.width) std::memcpy(dst, src, frame.width);
            else for (unsigned x = 0; x < frame.width; ++x)
                dst[x] = src[x*source.width/frame.width];
#endif
        }
        frame.pts = source.timestamp_ns / 1000;
        // The CV610 VENC input interface expects even VI reference values.
        frame.time_ref = uint32_t(source.sequence) * 2;
        check(ss_mpi_sys_flush_cache(frame.phys_addr[0], mapped, layout.vb_size), "ss_mpi_sys_flush_cache");
        check(ss_mpi_venc_send_frame(channel, &input, 200), "ss_mpi_venc_send_frame");

        std::array<ot_venc_pack, OT_VENC_MAX_PACK_INFO_NUM> packets{};
        ot_venc_stream stream{};
        stream.pack = packets.data();
        stream.pack_cnt = packets.size();
        check(ss_mpi_venc_get_stream(channel, &stream, 500), "ss_mpi_venc_get_stream");
        std::vector<uint8_t> jpeg;
        try {
            if (stream.pack_cnt > packets.size())
                throw std::runtime_error("Too many JPEG packets");
            for (unsigned i = 0; i < stream.pack_cnt; ++i) {
                const auto& packet = packets[i];
                if (!packet.addr || packet.offset > packet.len)
                    throw std::runtime_error("Invalid JPEG packet");
                jpeg.insert(jpeg.end(), packet.addr + packet.offset, packet.addr + packet.len);
            }
        } catch (...) {
            ss_mpi_venc_release_stream(channel, &stream);
            throw;
        }
        check(ss_mpi_venc_release_stream(channel, &stream), "ss_mpi_venc_release_stream");
        if (jpeg.size() < 4 || jpeg[0] != 0xff || jpeg[1] != 0xd8 ||
            jpeg[jpeg.size()-2] != 0xff || jpeg.back() != 0xd9)
            throw std::runtime_error("Hardware JPEG returned invalid image");
        return jpeg;
    }
};

TidePreviewEncoder::TidePreviewEncoder(unsigned width, unsigned height) : impl_(new Impl(width, height)) {}
TidePreviewEncoder::~TidePreviewEncoder() = default;
std::vector<uint8_t> TidePreviewEncoder::encode(const TidePreviewFrame& frame) { return impl_->encode(frame); }
