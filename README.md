# TideSense

简体中文 | [English](README.en.md)

TideSense 系列视觉惯性里程计（VIO）有双目版 **TideSense** 和单目版 **TideSense Nano**，均可在板端运行 Linux 与 VIO。
本仓库提供板级 SDK、传感器驱动、标定、录制及 VIO 工具。

## 硬件

| 项目 | TideSense（双目） | TideSense Nano（单目） |
| --- | --- | --- |
| 外观 | ![TideSense 双目板](assets/tidesense-hardware.png) | ![TideSense Nano 单目板](assets/tidesense-nano-hardware.png) |
| 主控 | SG2002，Arm Cortex-A53 | Hi3516CV610，Arm Cortex-A7 |
| 相机 | 双 OV9281 全局快门，设计基线 50 mm | 单颗 OV9281 全局快门，支持 1280×800 和 640×400 |
| IMU | SPI2 自动识别 SC7U22（200 Hz）或 LSM6DSO（208 Hz），INT1 中断时间戳 | SPI1 接入 LSM6DSO（208 Hz） |
| 硬件同步 | 每 10 次 IMU 中断触发一次双目 FSIN，标称 20 Hz 或 20.8 Hz | 每 10 次陀螺仪中断触发一次 FSIN，标称 20.8 Hz |
| 存储 | 纯 SD 卡启动，无需 SPI NOR/NAND | SPI NOR 启动，SD 卡存放录制数据和 OpenVINS |
| USB RNDIS | `192.168.123.99` | `192.168.123.98` |
| 开源硬件 | [TideSense 硬件设计](https://oshwhub.com/brics-hospital-drone-team/project_hpetjiuj) | [TideSense Nano 硬件设计](https://oshwhub.com/brics-hospital-drone-team/project_cqhtaoym) |

双目版左右相机的 I²C 7 位地址分别为 `0x10` 和 `0x60`，MIPI 分别使用 2 条和 1 条数据通道，右相机倒装 180°。引脚见 [pin.md](pin.md)，手册见 [文档仓库](https://github.com/HumpbackLab/tidesense_docs)。

## 功能与文档

### TideSense Nano（单目）

在 [TideConfigurator](https://github.com/HumpbackLab/tide_configurator/blob/master/README.md#tidesense-nano) 中选择 **TideSense Nano**，即可预览单目图像、同步录制图像与 IMU 数据、完成相机与 IMU 联合标定，并部署和运行 OpenVINS。
实时 OpenVINS 使用原生 640×400 模式，请用同一模式采集标定数据。相机模式与硬件同步配置见 [tide_cam](tide_cam/README.md#构建-cv610)。

### TideSense（双目）

| 功能 | 入口 |
| --- | --- |
| SchurVINS，20 Hz 视觉校正 / 200 Hz 预测 | [SchurVINS](scripts/schurvins/README.md) |
| OpenVINS，实时及离线对比 | [OpenVINS](scripts/vio-compare/openvins/README.md) |
| 独立双目/IMU 录制、导出 EuRoC / ROS bag | [数据集](scripts/dataset/README.md) |
| 双目与相机–IMU 标定 | [标定](scripts/calibration/README.md) |
| USB 双目 MJPEG + IMU | [UVC](scripts/uvc/README.md) |
| 双目模拟事件预览，50 fps，自动曝光与灯光锁相 | [事件相机档](scripts/uvc/README.md#双目模拟事件预览) |
| 210 fps 高速双目模拟事件 | [events210](scripts/uvc/README.md#高速双目模拟事件) |
| 毫米深度与 CameraInfo | [深度](scripts/depth/README.md) |
| 共享帧 VIO 与 US³Net 双目 AI 深度 | [联合模式](scripts/vio-depth/README.md) |
| C906 + TPU 双目深度与 A53 VIO（实验） | [C906 深度](scripts/c906-depth/README.md) |
| 网页预览与设置 | [TideConfigurator](https://github.com/HumpbackLab/tide_configurator) |
| 性能采样与硬件卸载实验 | [perf](scripts/perf/README.md)、[对比工具](scripts/vio-compare/README.md) |

ROS 2 通信按需启用，VIO 可独立运行。随包标定来自测试板，更换硬件后需重新标定。

## 编译

### TideSense Nano（单目，Hi3516CV610）

按 [Nano 开发环境与镜像构建](scripts/nano/README.md) 生成发布包 `install/nano/tidesense-nano.tar.gz`。解压后用 `image/` 烧写 SPI NOR。如需 OpenVINS，请插入 SD 卡并启动设备，在 TideConfigurator 的「VIO 部署」页直接上传 `openvins-nano.tar.gz`。

### TideSense（双目，SG2002）

在宿主机克隆工程并进入根目录，运行 `./setup.sh` 进入开发容器：

```sh
git clone https://github.com/HumpbackLab/tidesense.git
cd tidesense
./setup.sh
```

进入容器后：

```sh
./scripts/repo_clone.sh --gitclone ./scripts/subtree.xml
source build/envsetup_soc.sh
defconfig sg2002_tidesense_arm64_sd
clean_all
build_all
```

克隆脚本按清单下载各仓库，并初始化它们的子模块。
构建使用已加载的 ROS 2，或通过 `TIDESENSE_ROS_SETUP` 指定 `setup.bash`；首次下载锁定依赖。
构建前按[联合模式说明](scripts/vio-depth/README.md)准备 US³Net 模型，或设置 `TIDESENSE_US3NET_MODEL` 指向已编译的 BF16 模型。
默认预装 SchurVINS、dataset、UVC、depth 和 perf。原生 ROS 2 版 SchurVINS 内置[可热开关的深度模块](scripts/schurvins/modules/README.md)，可选用 [C906 加速](scripts/c906-us3net/README.md)。

整卡镜像：`install/soc_sg2002_tidesense_arm64_sd/tidesense-sdcard.img`。
包含 BOOT/ROOTFS/DATA，首次启动自动扩容 DATA；[烧录及重新打包](build/boards/cv181x/sg2002_tidesense_arm64_sd/README.md#制作并烧录-sd-卡)。
新烧录设备的登录用户名为 `root`，密码为 `tidesense`。
构建或整卡镜像生成失败时返回失败。

## 更新子库

[双目版清单](scripts/subtree.xml)和 [Nano 清单](scripts/nano.xml) 都从 `master` 拉取独立的 `tide_configurator/`（GPLv3）和 `docs/`。这两个仓库更新后无需提交主库。只更新它们时，在主库根目录执行以下命令。

```sh
git -C tide_configurator pull --ff-only
git -C docs pull --ff-only
```

从旧版升级时，克隆脚本会保留已有目录。如果旧子模块处于分离 HEAD 状态，请先保存本地改动，在对应目录运行 `git switch master`。

以下命令更新所选清单中各仓库的当前分支。更新 Nano 时将 `manifest` 设为 `scripts/nano.xml`。

```bash
manifest=scripts/subtree.xml
while IFS= read -r repo; do
  printf '\n更新 %s\n' "$repo"
  test -e "$repo/.git" && git -C "$repo" pull --ff-only || break
done < <(python3 - "$manifest" <<'PYCODE'
import sys
import xml.etree.ElementTree as ET
for project in ET.parse(sys.argv[1]).getroot().findall("project"):
    print(project.get("path") or project.attrib["name"])
PYCODE
)
```

## 社区交流

[加入 Discord](https://discord.gg/QAdBP3ePCn) · QQ 群号 `783409901`
