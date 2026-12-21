[English](#english)

# TideSense Nano 构建

在无空格的 SDK 路径下运行。首次构建需联网拉取 [Nano 清单](../nano.xml)中的仓库和子模块。推荐使用开发容器。

```sh
./scripts/dev-container.sh build
TIDESENSE_DEV_IMAGE=localhost/tidesense-dev:ubuntu24.04 \
    ./setup.sh -lc 'JOBS=4 bash scripts/nano/build.sh all'
```

已有 ARM hard-float 交叉工具链、ROS 2 和打包工具时，可在宿主机直接构建。默认是 debug，发布构建和打包都要设置 `NANO_BUILD_MODE=release`。

```sh
source scripts/nano/env.sh
JOBS=4 bash "$TIDESENSE_SDK/scripts/nano/build.sh" all
(cd "$NANO_BUILD" && sha256sum -c tidesense-nano.tar.gz.sha256 tidesense-nano-nor.tar.gz.sha256 openvins-nano.tar.gz.sha256)
```

## 产物与烧写

解压完整发布包 `install/nano/tidesense-nano.tar.gz`，用 BurnTool 加载 `image/nor_burn_table.xml` 烧写 SPI NOR。构建过程不写设备。单独的固件包 `tidesense-nano-nor.tar.gz` 仍保留在构建目录。

如需 OpenVINS，插入 FAT32 格式的 SD 卡再开机。在 TideConfigurator 的「VIO 部署」页直接上传包内的 `openvins-nano.tar.gz`，无需再次解压。随包标定仅供试跑，正式使用前和重新部署后请应用本机标定。

USB 恢复时先让 BurnTool 等待连接，再上电。若手动向 `0x0F0000` 写入 `USB!` 进入恢复，完成后擦除该地址起的 64 KiB 扇区。

## English

Use an SDK path without spaces. The first build downloads the repositories and submodules in the [Nano manifest](../nano.xml). To use the development container, run these commands from the SDK root.

```sh
./scripts/dev-container.sh build
TIDESENSE_DEV_IMAGE=localhost/tidesense-dev:ubuntu24.04 \
    ./setup.sh -lc 'JOBS=4 bash scripts/nano/build.sh all'
```

With an ARM hard-float cross-compiler, ROS 2 and packaging tools installed, build directly on the host. Debug is the default. For a release, set `NANO_BUILD_MODE=release` for both building and packaging.

```sh
source scripts/nano/env.sh
JOBS=4 bash "$TIDESENSE_SDK/scripts/nano/build.sh" all
(cd "$NANO_BUILD" && sha256sum -c tidesense-nano.tar.gz.sha256 tidesense-nano-nor.tar.gz.sha256 openvins-nano.tar.gz.sha256)
```

### Outputs and flashing

Extract `install/nano/tidesense-nano.tar.gz` and load `image/nor_burn_table.xml` in BurnTool to flash SPI NOR. Building alone leaves flash untouched. The build directory also retains the firmware-only archive `tidesense-nano-nor.tar.gz`.

To run OpenVINS, boot with a FAT32 SD card inserted and upload the enclosed `openvins-nano.tar.gz` directly on the VIO deployment page in TideConfigurator. Keep the installer compressed. The bundled calibration is for trial runs. Apply your own board calibration before regular use and after each deployment.

For USB recovery, start BurnTool in waiting mode before powering on. If you wrote `USB!` at `0x0F0000` to force recovery, erase the 64 KiB sector starting there after recovery.
