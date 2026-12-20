# TideSense Nano 构建

在 TideSense 仓库的根目录执行。脚本从自身位置设置 `TIDESENSE_SDK`，切换到其他目录后仍可使用。工作区路径请避免空格，厂商 Makefile 会拆分带空格的路径。

```bash
source scripts/nano/env.sh
JOBS=4 bash "$TIDESENSE_SDK/scripts/nano/build.sh" all
```

固件默认使用 debug 配置。需要 release 固件时，在构建和打包步骤都设置 `NANO_BUILD_MODE=release`。

## TideSense 开发容器

开发镜像使用 Ubuntu 24.04 和 ROS 2 Jazzy，包含 Nano 的 ARM hard-float 交叉编译器、SPI NOR 打包工具和 QEMU。从当前仓库构建并使用本地开发镜像。

```bash
./scripts/dev-container.sh build
TIDESENSE_DEV_IMAGE=localhost/tidesense-dev:ubuntu24.04 \
    ./setup.sh -lc 'JOBS=4 bash scripts/nano/build.sh all'
```

## 主机环境

验证环境为 Ubuntu 22.04 x86_64，使用系统的 ARM hard-float 交叉编译器和 ROS 2 Humble 的主机 IDL 工具。多版本 ROS 共存时，设置 `TIDESENSE_ROS_SETUP` 指向所需的 `setup.bash`。首次构建需要联网并能读取 [nano.xml](../nano.xml) 中的仓库及其子模块。Nano 与双目版共用 `tide_configurator/` 和 `docs/`。可通过 `PIP_INDEX_URL` 选择 Python 软件源。

除 ROS 2 之外，建议安装以下软件包。QEMU、主机 OpenCV 和 yaml-cpp 用于验证。

```bash
sudo apt-get install build-essential git git-lfs curl ca-certificates cmake pkg-config \
    python3-venv python3-yaml bison flex bc autoconf automake gettext libtool patch \
    libssl-dev libelf-dev libncurses-dev zlib1g-dev cpio u-boot-tools device-tree-compiler \
    mtd-utils e2fsprogs fakeroot xz-utils zip unzip rsync xxd gawk bzip2 \
    gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf libeigen3-dev \
    libopencv-dev libyaml-cpp-dev qemu-user
```

## 分步构建

`all` 依次执行以下步骤。单独执行某一步时保留前面生成的文件。

```bash
source scripts/nano/env.sh
bash "$TIDESENSE_SDK/scripts/nano/setup.sh"
bash "$TIDESENSE_SDK/scripts/nano/build.sh" sdk
bash "$TIDESENSE_SDK/scripts/nano/build.sh" image
bash "$TIDESENSE_SDK/scripts/nano/build.sh" openvins
bash "$TIDESENSE_SDK/scripts/nano/build.sh" ros2
bash "$TIDESENSE_SDK/scripts/nano/build.sh" package
```

- `setup.sh` 复用现有检出，首次拉取使用清单中的分支。Hi3516CV610 从 `a04fd74` 起、OpenVINS 从 `d9c3994` 起直接使用 `TIDESENSE_SDK` 定位工作区。子模块按 SDK 的 gitlink 检出。海思 musl 工具链来自 SDK 的 Git LFS，解压前校验 SHA-256。
- `sdk` 编译 Nano U-Boot、环境、内核、基础根文件系统、MPP 模块及示例。SDK 的基础输出在 `$CV610_SDK_DIR/output/tidesense_nano`。
- `image` 从 `$TIDESENSE_SDK/tide_cam` 编译共享 ISP 录制器，加入相机运行库、驱动和寄存器表，重新打包 JFFS2。检查 ELF 依赖和 SPI NOR 分区容量。独立相机示例可另用 `bash "$TIDE_CAM_DIR/build.sh"` 构建。
- `openvins` 在 `$OPENVINS_ROOT/deps` 准备静态库。实时和回放估计器使用 armhf glibc，默认 FP32，摄像头和 IVE LK 进程使用海思 musl。
- `ros2` 使用 `scripts/schurvins/native_dds/sources.repos` 指定的源代码交叉编译 ARMv7 ROS 2、Cyclone DDS 和位姿发布程序。主机 Python 环境保存在工作区的 `install` 下。
- `package` 使用 Configurator 的 Nano 打包工具。设备专属标定需单独应用，实时运行前使用这块板的相机和 IMU 联合标定。

## 产物与校验

工作区产物放在 `$TIDESENSE_SDK/install/nano`，即 `$NANO_BUILD`。

| 路径 | 用途 |
| --- | --- |
| `image/nor_burn_table.xml` | SPI NOR 烧写分区表，同目录有四个分区文件 |
| `tidesense-nano-nor.tar.gz` | 上述烧写目录的压缩包，解压后使用分区表 |
| `openvins/{bundle,ive,ros2}` | 实时与回放程序、IVE 辅助进程、ROS 2 发布程序 |
| `openvins-nano.tar.gz` | Configurator 安装包，设备路径由 `tide_configurator/boards/tidesense_nano/board.conf` 指定 |

```bash
(cd "$NANO_BUILD" && sha256sum -c tidesense-nano-nor.tar.gz.sha256 openvins-nano.tar.gz.sha256)
(cd "$NANO_BUILD/image" && sha256sum -c SHA256SUMS)
mkimage -l "$NANO_BUILD/image/uImage"
qemu-arm -cpu cortex-a7 "$NANO_BUILD/openvins/arm-fp32/openvins_imu_feed_test"
```

构建不会连接设备或烧写闪存。

## USB 烧写恢复

SPI NOR 的 FIT 头、默认配置或 zImage magic 无效，或者 U-Boot 找不到 `bootcmd` 时，会进入原厂 USB 烧写。内核正常时，可在 BurnTool 按地址写入 ASCII `USB!`（十六进制 `55 53 42 21`）到 `0x0F0000`，再重启。恢复完成后擦除 `0x0F0000` 起的 64 KiB 扇区。BurnTool 先开始等待连接，再给板子上电。
