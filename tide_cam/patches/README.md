[English](#english)

# SG2002 相机补丁

[RAW 队列补丁](sg2002-raw-queue-rearm.patch)在缓冲归还后重启空闲的采集前端，避免高速双目采集卡住。

[单色 ISP 补丁](sg2002-isp-mono.patch)修正关闭色差校正和时域降噪时的 ISP 配置。

## English

The [RAW queue patch](sg2002-raw-queue-rearm.patch) restarts idle capture when a buffer returns, preventing stalls during high-speed stereo capture.

The [monochrome ISP patch](sg2002-isp-mono.patch) fixes ISP settings when chromatic aberration correction and temporal noise reduction are disabled.
