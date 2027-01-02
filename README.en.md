# TideSense

[简体中文](README.md) | English

The TideSense family includes the stereo **TideSense** and the monocular **TideSense Nano**. Both run Linux and visual-inertial odometry (VIO) on board.
This repository provides the board SDK, sensor drivers, calibration, recording, and VIO tools.

## Hardware

| Component | TideSense (stereo) | TideSense Nano (monocular) |
| --- | --- | --- |
| Board | ![TideSense stereo board](assets/tidesense-hardware.png) | ![TideSense Nano monocular board](assets/tidesense-nano-hardware.png) |
| SoC | SG2002, Arm Cortex-A53 | Hi3516CV610, Arm Cortex-A7 |
| Cameras | Two OV9281 global shutter cameras with a 50 mm nominal baseline | One OV9281 global shutter camera with 1280×800 and 640×400 modes |
| IMU | SPI2 auto-detects SC7U22 (200 Hz) or LSM6DSO (208 Hz), with INT1 interrupt timestamps | LSM6DSO (208 Hz) on SPI1 |
| Hardware sync | One stereo FSIN trigger every 10 IMU interrupts, nominally 20 Hz or 20.8 Hz | One FSIN trigger every 10 gyroscope interrupts, nominally 20.8 Hz |
| Storage | Boots from SD without SPI NOR/NAND | Boots from SPI NOR and stores recordings and OpenVINS on the SD card |
| USB RNDIS | `192.168.123.99` | `192.168.123.98` |
| Open hardware | [TideSense design](https://oshwhub.com/brics-hospital-drone-team/project_hpetjiuj) | [TideSense Nano design](https://oshwhub.com/brics-hospital-drone-team/project_cqhtaoym) |

On the stereo board, the left camera uses 7-bit I²C address `0x10` and two MIPI lanes. The right camera uses `0x60` and one MIPI lane and is mounted upside down (180°).
See [pin.md](pin.md) for pin assignments and the [documentation repository](https://github.com/HumpbackLab/tidesense_docs) for manuals.

## Features and documentation

### TideSense Nano (monocular)

Select **TideSense Nano** in [TideConfigurator](https://github.com/HumpbackLab/tide_configurator/blob/master/README.en.md#tidesense-nano) to preview images, record synchronized images and IMU data, calibrate the camera and IMU together, and deploy and run OpenVINS.
Use the native 640×400 mode for both calibration and live OpenVINS. See [tide_cam](tide_cam/README.md#构建-cv610) for camera modes and hardware synchronization.

### TideSense (stereo)

| Feature | Documentation |
| --- | --- |
| SchurVINS, 20 Hz visual corrections / 200 Hz prediction | [SchurVINS](scripts/schurvins/README.md) |
| OpenVINS, live operation and offline comparisons | [OpenVINS](scripts/vio-compare/openvins/README.md) |
| Standalone stereo/IMU recording, EuRoC / ROS bag export | [Datasets](scripts/dataset/README.md) |
| Stereo and camera–IMU calibration | [Calibration](scripts/calibration/README.md) |
| USB stereo MJPEG + IMU | [UVC](scripts/uvc/README.md) |
| Simulated stereo event preview at 50 fps with auto exposure and light phase locking | [events50](scripts/uvc/README.md#双目模拟事件预览) |
| Simulated stereo events at 210 fps | [events210](scripts/uvc/README.md#高速双目模拟事件) |
| Depth in millimeters and CameraInfo | [Depth](scripts/depth/README.md) |
| VIO and US³Net stereo AI depth from shared frames | [Combined mode](scripts/vio-depth/README.md) |
| C906 + TPU depth with A53 VIO (experimental) | [C906 depth (Chinese)](scripts/c906-depth/README.md) |
| Browser preview and settings | [TideConfigurator](https://github.com/HumpbackLab/tide_configurator/blob/master/README.en.md) |
| Performance profiling and hardware offload experiments | [perf](scripts/perf/README.md), [Comparison tools](scripts/vio-compare/README.md) |

Enable ROS 2 communication as needed; VIO can run independently.
The bundled calibration comes from the test board. Recalibrate when using different hardware.

## Build

### TideSense Nano (monocular, Hi3516CV610)

Follow the [Nano build guide](scripts/nano/README.md) to create `install/nano/tidesense-nano.tar.gz`. Extract the archive and flash the SPI NOR firmware from `image/`. To use OpenVINS, boot with an SD card inserted and upload `openvins-nano.tar.gz` directly on the VIO deployment page in TideConfigurator.

### TideSense (stereo, SG2002)

Clone the repository on the host, enter its root, and run `./setup.sh` to enter
the development container:

```sh
git clone https://github.com/HumpbackLab/tidesense.git
cd tidesense
./setup.sh
```

Inside the container:

```sh
./scripts/repo_clone.sh --gitclone ./scripts/subtree.xml
source build/envsetup_soc.sh
defconfig sg2002_tidesense_arm64_sd
clean_all
build_all
```

The clone script downloads the repositories in the manifest and initializes their submodules.
The build uses the sourced ROS 2 environment, or the `setup.bash` specified by `TIDESENSE_ROS_SETUP`.
Pinned dependencies are downloaded on the first build.
Before building, [prepare the US³Net model](scripts/vio-depth/README.md#english) or set `TIDESENSE_US3NET_MODEL` to a compiled BF16 model.
SchurVINS, dataset, UVC, depth and perf are preinstalled by default. Native ROS 2 SchurVINS includes a [switchable stereo depth module](scripts/schurvins/modules/README.md#english) with [optional C906 acceleration](scripts/c906-us3net/README.md).

SD card image: `install/soc_sg2002_tidesense_arm64_sd/tidesense-sdcard.img`.
It contains BOOT, ROOTFS, and DATA partitions; DATA expands automatically on the first boot.
See [flashing and repacking](build/boards/cv181x/sg2002_tidesense_arm64_sd/README.md#制作并烧录-sd-卡).
Newly flashed devices use username `root` and password `tidesense`.
The build returns a failure status if compilation or SD card image generation fails.

## Update component repositories

The [stereo manifest](scripts/subtree.xml) and [Nano manifest](scripts/nano.xml) both clone the `master` branch of two independent repositories, `tide_configurator/` (GPLv3) and `docs/`. Updates to either repository require no commit in the SDK. To update just these two, run the following commands from the SDK root.

```sh
git -C tide_configurator pull --ff-only
git -C docs pull --ff-only
```

When upgrading, the clone script keeps existing checkouts. If a former submodule has a detached HEAD, save any local changes and run `git switch master` in that directory first.

The following commands update the current branch of each repository in the selected manifest. For Nano, set `manifest` to `scripts/nano.xml`.

```bash
manifest=scripts/subtree.xml
while IFS= read -r repo; do
  printf '\nUpdating %s\n' "$repo"
  test -e "$repo/.git" && git -C "$repo" pull --ff-only || break
done < <(python3 - "$manifest" <<'PYCODE'
import sys
import xml.etree.ElementTree as ET
for project in ET.parse(sys.argv[1]).getroot().findall("project"):
    print(project.get("path") or project.attrib["name"])
PYCODE
)
```

## Community

[Join Discord](https://discord.gg/QAdBP3ePCn) · QQ group `783409901`
