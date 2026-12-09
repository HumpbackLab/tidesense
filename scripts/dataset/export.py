#!/usr/bin/env python3
"""Validate/export TideSense raw capture to EuRoC layout, SchurVINS and ROS1 bag.
Images are lossless PNG. No ROS installation required; --bag uses rosbags/numpy.
"""
import argparse
from contextlib import ExitStack
import csv
import json
import math
from pathlib import Path
import shutil
import struct
import zlib
import yaml

MAGIC = b'TIDESENSE_RAW_V1\n'
HEADER = struct.Struct('<IIIIQQQIIII')
PIXELS = 640 * 400
RECORD = HEADER.size + 2 * PIXELS
RESOLUTIONS = {(640, 400), (640, 480), (1280, 800)}
MAX_RECORD = HEADER.size + 2 * 1280 * 800


def image_bytes(header):
    if (header[0], header[1], header[9], header[10]) != (0x54444341, 1, 1, 0):
        raise ValueError('Invalid camera header or FSIN disabled')
    if (header[2], header[3]) not in RESOLUTIONS:
        raise ValueError('Unsupported capture resolution')
    return header[2] * header[3]


def frames(source):
    with (source / 'frames.bin').open('rb') as f:
        magic = f.read(len(MAGIC))
        compressed = magic == b'TIDESENSE_ZST_V1\n'
        legacy_mono = magic == b'TIDESENSE_MON_V1\n'
        if magic != MAGIC and not compressed and not legacy_mono:
            raise ValueError('Invalid archive magic')
        if compressed:
            import zstandard
            decompressor = zstandard.ZstdDecompressor()
        while True:
            if compressed or legacy_mono:
                length = f.read(4)
                if not length:
                    return
                if len(length) != 4:
                    raise ValueError('Truncated record length')
                size = struct.unpack('<I', length)[0]
                if not 0 < size <= MAX_RECORD + MAX_RECORD // 128 + 4096:
                    raise ValueError('Invalid compressed record size')
                data = f.read(size)
                if len(data) != size:
                    raise ValueError('Truncated compressed record')
                if legacy_mono:
                    try:
                        codec = zlib.decompressobj()
                        data = codec.decompress(data, MAX_RECORD+1)
                        if not codec.eof or codec.unused_data or len(data) > MAX_RECORD:
                            raise ValueError('Invalid mono frame size or trailing data')
                    except zlib.error as exc:
                        raise ValueError(f'Frame decompression/checksum failed: {exc}') from exc
                else:
                    try:
                        content_size = zstandard.frame_content_size(data)
                        if content_size not in (zstandard.CONTENTSIZE_UNKNOWN, zstandard.CONTENTSIZE_ERROR) and content_size > MAX_RECORD:
                            raise ValueError('Oversized decompressed frame')
                        data = decompressor.decompress(data, max_output_size=MAX_RECORD)
                    except zstandard.ZstdError as exc:
                        raise ValueError(f'Frame decompression/checksum failed: {exc}') from exc
            else:
                header_data = f.read(HEADER.size)
                if not header_data:
                    return
                if len(header_data) != HEADER.size:
                    raise ValueError('Truncated frame header')
                count = image_bytes(HEADER.unpack(header_data))
                data = header_data + f.read(2 * count)
            if len(data) < HEADER.size:
                raise ValueError('Truncated/invalid frame record; refuse export')
            h = HEADER.unpack_from(data)
            count = image_bytes(h)
            mono = h[6] == 0
            if len(data) != HEADER.size + (1 if mono else 2) * count or (not compressed and mono != legacy_mono):
                raise ValueError('Truncated/invalid frame record; refuse export')
            pixels = data[HEADER.size:]
            if compressed or legacy_mono:
                import numpy as np
                residual = np.frombuffer(pixels, dtype=np.uint8).reshape(-1, h[2])
                pixels = np.cumsum(residual, axis=1, dtype=np.uint8).tobytes()
            yield h, pixels[:count], pixels[count:]


def imu_rows(source):
    with (source / 'imu.csv').open() as f:
        for row in csv.reader(line for line in f if not line.startswith('#')):
            if len(row) not in (7, 10):
                raise ValueError('IMU CSV requires timestamp + 6 SI values (or legacy 9-value rows)')
            t, values = int(row[0]), [float(v) for v in row[1:]]
            if t <= 0 or not all(math.isfinite(v) for v in values):
                raise ValueError('Invalid IMU timestamp/value')
            # Legacy archives carry the original accelerometer in the last three columns.
            yield t, values if len(values)==6 else values[:3]+values[6:]


def validate(source, offset):
    if not (source / 'COMPLETE').is_file() or (source / 'INCOMPLETE').exists():
        raise ValueError('Dataset is incomplete; refuse to present it as a valid dataset')
    meta = yaml.safe_load((source / 'metadata.yaml').read_text())
    if not isinstance(meta, dict) or meta.get('schema') not in (
        'tidesense-dataset-v1', 'tidesense-dataset-v2', 'tidesense-nano-dataset-v1', 'tidesense-dataset-v3'
    ) or not meta.get('complete'):
        raise ValueError('Invalid metadata schema/completion')
    normalized = meta['schema'] == 'tidesense-dataset-v3'
    legacy_mono = meta['schema'] == 'tidesense-nano-dataset-v1'
    camera_count = meta.get('camera_count') if normalized else (1 if legacy_mono else 2)
    if type(camera_count) is not int or camera_count not in (1, 2):
        raise ValueError('Invalid recording camera count')
    gap_limit = meta.get('camera_gap_limit_ns') if normalized else (250000000 if legacy_mono else 75000000)
    if type(gap_limit) is not int or not 0 < gap_limit <= 250000000:
        raise ValueError('Invalid camera gap limit')
    capture_drops = queue_drops = legacy_drops = 0
    first = last = previous = None
    count = 0
    resolution = None
    for h, _, _ in frames(source):
        magic, version, width, height, seq, left, right, lr, rr, flags, reserved = h
        image_bytes(h)
        if resolution is None:
            resolution = [width, height]
        if resolution != [width, height]:
            raise ValueError('Resolution changed within recording')
        if (not left or left+offset <= 0 or
                (camera_count == 2 and (not right or abs(right-left) > 20000000)) or
                (camera_count == 1 and (right or rr))):
            raise ValueError('Invalid camera timestamp/skew')
        if previous:
            if not 0 < left-previous[5] <= gap_limit or (
                    camera_count == 2 and not 0 < right-previous[6] <= gap_limit):
                raise ValueError('Camera gap/nonmonotonic sequence')
            source_step = (lr-previous[7]) % 2**32
            queue_step = seq-previous[4]
            if normalized:
                if not 0 < queue_step <= source_step < 2**31 or (
                        camera_count == 2 and (rr-previous[8]) % 2**32 != source_step):
                    raise ValueError('Camera gap/nonmonotonic sequence')
                capture_drops += source_step-queue_step
                queue_drops += queue_step-1
            elif legacy_mono:
                if source_step % 2 or not 0 < queue_step <= source_step//2:
                    raise ValueError('Camera gap/nonmonotonic sequence')
                legacy_drops += source_step//2-1
            elif queue_step != 1 or source_step != 1 or (rr-previous[8]) % 2**32 != 1:
                raise ValueError('Camera gap/nonmonotonic sequence')
        previous = h
        if first is None:
            first = left+offset
        last = left+offset
        count += 1
    imu_first = imu_last = None
    samples = 0
    for t, _ in imu_rows(source):
        if imu_last is not None and not 0 < t-imu_last <= 7500000:
            raise ValueError('IMU gap/nonmonotonic timestamp')
        if imu_first is None:
            imu_first = t
        imu_last = t
        samples += 1
    if count < 2 or samples < 2 or not imu_first < first <= last < imu_last:
        raise ValueError('Insufficient frames/IMU or IMU does not bracket image time range')
    if count != meta['pairs'] or samples != meta['imu_samples']:
        raise ValueError('Metadata counts differ from archive (truncation/corruption)')
    if 'width' in meta and [meta['width'], meta.get('height')] != resolution:
        raise ValueError('Metadata dimensions differ from archive')
    report = dict(pairs=count, imu_samples=samples, resolution=resolution, camera_hz=(count-1)*1e9/(last-first),
                  imu_hz=(samples-1)*1e9/(imu_last-imu_first), camera_offset_ns=offset, camera_count=camera_count)
    if normalized:
        drops = dict(dropped_capture_frames=capture_drops, dropped_queue_frames=queue_drops,
                     dropped_frames=capture_drops+queue_drops)
        if any(type(meta.get(key)) is not int or meta[key] != value for key, value in drops.items()):
            raise ValueError('Camera drop count differs from the archive')
        report.update(drops)
    elif legacy_mono:
        if meta.get('dropped_frames') != legacy_drops:
            raise ValueError('Camera drop count differs from the archive')
        report['dropped_frames'] = legacy_drops
    return report


def png(data, width=640, height=400):
    if len(data) != width * height:
        raise ValueError('PNG pixels do not match image dimensions')
    def chunk(kind, value):
        return struct.pack('>I', len(value)) + kind + value + struct.pack('>I', zlib.crc32(kind+value))
    scan = b''.join(b'\0'+data[i:i+width] for i in range(0, len(data), width))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 0, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(scan, 1))+chunk(b'IEND', b''))


def bag(source, destination, offset, camera_count):
    import numpy as np
    from rosbags.rosbag1 import Writer
    from rosbags.typesys import Stores, get_typestore
    store = get_typestore(Stores.ROS1_NOETIC)
    types = store.types
    Time = types['builtin_interfaces/msg/Time']
    Header = types['std_msgs/msg/Header']
    Image = types['sensor_msgs/msg/Image']
    Imu = types['sensor_msgs/msg/Imu']
    Vector = types['geometry_msgs/msg/Vector3']
    Quaternion = types['geometry_msgs/msg/Quaternion']
    def header(t, frame):
        return Header(seq=0, stamp=Time(sec=t//10**9, nanosec=t % 10**9), frame_id=frame)
    with Writer(destination) as writer:
        cams = [writer.add_connection(f'/cam{i}/image_raw', Image.__msgtype__, typestore=store) for i in range(camera_count)]
        inertial = writer.add_connection('/imu0', Imu.__msgtype__, typestore=store)
        def write_imu(t, v):
            covariance = np.zeros(9, dtype=np.float64)
            orientation_covariance = covariance.copy()
            orientation_covariance[0] = -1.0
            message = Imu(header(t, 'imu0'), Quaternion(0., 0., 0., 1.), orientation_covariance,
                          Vector(*v[:3]), covariance, Vector(*v[3:6]), covariance)
            writer.write(inertial, t, store.serialize_ros1(message, Imu.__msgtype__))
        samples = iter(imu_rows(source))
        current = next(samples, None)
        for h, left, right in frames(source):
            t = h[5]+offset
            while current and current[0] <= t:
                write_imu(*current)
                current = next(samples, None)
            for i, pixels in enumerate((left, right)[:camera_count]):
                msg = Image(header(t, f'cam{i}'), h[3], h[2], 'mono8', 0, h[2], np.frombuffer(pixels, dtype=np.uint8))
                writer.write(cams[i], t, store.serialize_ros1(msg, Image.__msgtype__))
        while current:
            write_imu(*current)
            current = next(samples, None)


def export(source, output, calibration_path=None, offset_override=None, write_bag=False):
    if calibration_path is not None and not calibration_path.is_file():
        raise ValueError(f'Calibration file missing: {calibration_path}')
    calibration_path = calibration_path or source / 'calibration.yaml'
    calibration = yaml.safe_load(calibration_path.read_text()) if calibration_path.exists() else None
    if calibration is not None and (not isinstance(calibration, dict) or not isinstance(calibration.get('cameras'), list)):
        raise ValueError('Expected SchurVINS camera calibration')
    replay_ready = calibration is not None and calibration.get('imu_params', {}).get('input_domain') == 'raw_si'
    if calibration is not None and not replay_ready and offset_override != 0:
        raise ValueError('Calibration input domain must be raw_si; use --calibration with a newly exported or migrated configuration')
    offset = int(calibration.get('live_camera_time_offset_ns', 0)) if calibration else 0
    if offset_override is not None:
        offset = offset_override
    if abs(offset) > 10**9:
        raise ValueError('Camera offset must be within +/-1 second')
    report = validate(source, offset)
    camera_count = report['camera_count']
    if calibration is not None:
        if len(calibration['cameras']) != camera_count:
            raise ValueError('Calibration camera count differs from capture')
        for item in calibration['cameras']:
            camera = item.get('camera', {})
            if [camera.get('image_width'), camera.get('image_height')] != report['resolution']:
                raise ValueError('Calibration dimensions differ from capture resolution')
    if write_bag:
        import rosbags.rosbag1  # Fail before creating destination if dependency is missing.
        import numpy
    output.mkdir(parents=False, exist_ok=False)
    (output / 'INCOMPLETE').write_text('Export in progress\n')
    cameras = [f'cam{i}' for i in range(camera_count)]
    for cam in cameras:
        (output / 'mav0' / cam / 'data').mkdir(parents=True)
    (output / 'mav0/imu0').mkdir()
    with ExitStack() as files:
        csv_files = [files.enter_context((output / 'mav0' / cam / 'data.csv').open('w')) for cam in cameras]
        raw = files.enter_context((output / 'frames.csv').open('w'))
        stereo = None
        if camera_count == 2:
            stereo = files.enter_context((output / 'stereo.csv').open('w'))
            stereo.write('#timestamp_ns,left_image,right_image\n')
        for f in csv_files:
            f.write('#timestamp [ns],filename\n')
        raw.write('#export_ns,sequence,left_pts_ns,right_pts_ns,left_ref,right_ref,flags\n')
        for h, left, right in frames(source):
            t = h[5]+offset
            names = []
            for cam, pixels in zip(cameras, (left, right)):
                path = f'mav0/{cam}/data/{t}.png'
                (output / path).write_bytes(png(pixels, h[2], h[3]))
                names.append(path)
            if stereo:
                stereo.write(f'{t},{names[0]},{names[1]}\n')
            for f in csv_files:
                f.write(f'{t},{t}.png\n')
            raw.write(','.join(map(str, (t, *h[4:10])))+'\n')
    with (output / 'imu.csv').open('w') as imu:
        imu.write('#timestamp_ns,gx,gy,gz,ax,ay,az; nominal raw SI\n')
        for t, values in imu_rows(source):
            imu.write(str(t)+','+','.join(format(v, '.17g') for v in values)+'\n')
    shutil.copyfile(output / 'imu.csv', output / 'mav0/imu0/data.csv')
    if calibration:
        shutil.copyfile(calibration_path, output / 'calibration.yaml')
    if replay_ready:
        calibration['live_camera_time_offset_ns'] = 0
        calibration.setdefault('imu_params', {})['delay_imu_cam'] = 0.0
        (output / 'replay.yaml').write_text(yaml.safe_dump(calibration, sort_keys=False))
    for name in ('imu-source.yaml', 'camera-config.yaml', 'camera.conf', 'sensor_cfg.ini', 'metadata.yaml'):
        if (source / name).exists():
            shutil.copyfile(source / name, output / ('capture-'+name if name == 'metadata.yaml' else name))
    if write_bag:
        bag(source, output / 'dataset.bag', offset, camera_count)
    report.update(schur_replay_ready=replay_ready, image_orientation='original, not rectified or rotated',
                  imu='nominal raw SI; replay applies configured intrinsics once', imu_value_domain='raw_si',
                  bag_topics=[*(f'/{cam}/image_raw' for cam in cameras), '/imu0'] if write_bag else [])
    if camera_count == 2:
        report['stereo_timestamps'] = 'both use cam0 PTS plus offset; raw left/right PTS in frames.csv'
    (output / 'export.json').write_text(json.dumps(report, indent=2)+'\n')
    (output / 'INCOMPLETE').rename(output / 'COMPLETE')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--calibration', type=Path, help='SchurVINS YAML; default snapshot from capture')
    parser.add_argument('--time-offset-ns', type=int, help='Override cam0 shift; 0 retains raw PTS for recalibration')
    parser.add_argument('--bag', action='store_true', help='Also create ROS1 dataset.bag for OpenVINS/VINS-Fusion')
    args = parser.parse_args()
    try:
        print(json.dumps(export(args.source, args.output, args.calibration, args.time_offset_ns, args.bag), indent=2))
    except (ValueError, OSError, ImportError, KeyError, yaml.YAMLError) as exc:
        parser.exit(1, f'Export failed: {exc}\n')


if __name__ == '__main__':
    main()
