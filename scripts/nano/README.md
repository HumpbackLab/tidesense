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
(cd "$NANO_BUILD" && sha256sum -c tidesense-nano-nor.tar.gz.sha256 openvins-nano.tar.gz.sha256)
```

## 产物与烧写

`install/nano/` 下的 `tidesense-nano-nor.tar.gz` 解包后用 `image/nor_burn_table.xml` 烧写。`openvins-nano.tar.gz` 交给 TideConfigurator 安装，实时运行前应用本板标定。构建过程不写设备。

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
(cd "$NANO_BUILD" && sha256sum -c tidesense-nano-nor.tar.gz.sha256 openvins-nano.tar.gz.sha256)
```

### Outputs and flashing

Extract `install/nano/tidesense-nano-nor.tar.gz` and use the `image/nor_burn_table.xml` partition table to flash SPI NOR. Install `openvins-nano.tar.gz` with TideConfigurator and apply this board’s calibration before live use. Building alone leaves flash untouched.

For USB recovery, start BurnTool in waiting mode before powering on. If you wrote `USB!` at `0x0F0000` to force recovery, erase the 64 KiB sector starting there after recovery.
