#!/usr/bin/env python3
"""Format/corruption tests, including actual ROS1 serialization and readback."""
import importlib.util
from pathlib import Path
import struct
import tempfile
import unittest
import yaml
import zlib

spec = importlib.util.spec_from_file_location('dataset_export', Path(__file__).with_name('export.py'))
e = importlib.util.module_from_spec(spec)
spec.loader.exec_module(e)

class ExportTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.src = self.root/'capture'
        self.src.mkdir()
        (self.src/'COMPLETE').touch()
        (self.src/'metadata.yaml').write_text(yaml.safe_dump(dict(schema='tidesense-dataset-v2', complete=True, pairs=3, imu_samples=41)))
        with (self.src/'frames.bin').open('wb') as f:
            f.write(e.MAGIC)
            for i in range(3):
                t = 1000000000+i*50000000
                f.write(e.HEADER.pack(0x54444341, 1, 640, 400, i+1, t, t+2000000, i+10, i+10, 1, 0))
                f.write(bytes([i])*e.PIXELS + bytes([255-i])*e.PIXELS)
        (self.src/'imu.csv').write_text('#timestamp_ns,gx,gy,gz,ax,ay,az\n'+''.join(
            f'{950000000+i*5000000},0.1,0.2,0.3,1,2,9.8\n' for i in range(41)))
        cameras = [dict(camera=dict(image_width=640, image_height=400)) for _ in range(2)]
        (self.src/'calibration.yaml').write_text(yaml.safe_dump(dict(cameras=cameras, live_camera_time_offset_ns=10000000,
                                                                  imu_params={'input_domain':'raw_si'})))

    def test_roundtrip_bag_and_png(self):
        out = self.root/'export'
        report = e.export(self.src, out, write_bag=True)
        self.assertEqual(report['camera_offset_ns'], 10000000)
        self.assertTrue((out/'COMPLETE').exists())
        self.assertFalse((out/'INCOMPLETE').exists())
        self.assertEqual(yaml.safe_load((out/'replay.yaml').read_text())['live_camera_time_offset_ns'], 0)
        image = (out/'mav0/cam1/data/1010000000.png').read_bytes()
        n = struct.unpack_from('>I', image, 33)[0]
        self.assertEqual(zlib.decompress(image[41:41+n]), (b'\0'+b'\xff'*640)*400)
        from rosbags.highlevel import AnyReader
        with AnyReader([out/'dataset.bag']) as reader:
            counts = {}; last = 0
            for connection, stamp, raw in reader.messages():
                self.assertGreaterEqual(stamp, last); last = stamp
                msg = reader.deserialize(raw, connection.msgtype)
                self.assertEqual(stamp, msg.header.stamp.sec*10**9 + msg.header.stamp.nanosec)
                counts[connection.topic] = counts.get(connection.topic, 0)+1
                if connection.topic == '/imu0':
                    self.assertEqual(msg.orientation_covariance[0], -1)
                    self.assertEqual(msg.linear_acceleration.z, 9.8)
                else:
                    self.assertEqual(msg.encoding, 'mono8')
                    self.assertEqual(len(msg.data), e.PIXELS)
            self.assertEqual(counts, {'/cam0/image_raw': 3, '/cam1/image_raw': 3, '/imu0': 41})

    def test_legacy_raw_columns_are_used_for_all_exports(self):
        path = self.src/'imu.csv'
        path.write_text(path.read_text().replace(',1,2,9.8\n', ',9,8,7,1,2,9.8\n'))
        self.test_roundtrip_bag_and_png()
        rows = (self.root/'export/imu.csv').read_text().splitlines()
        self.assertEqual(rows[1].split(',')[4:], ['1','2','9.8000000000000007'])

    def compress_capture(self):
        import numpy as np
        import zstandard
        p = self.src/'frames.bin'
        data = p.read_bytes()[len(e.MAGIC):]
        compressed = bytearray(b'TIDESENSE_ZST_V1\n')
        for start in range(0, len(data), e.RECORD):
            frame = data[start:start+e.RECORD]
            pixels = np.frombuffer(frame[e.HEADER.size:], dtype=np.uint8).reshape(800, 640)
            filtered = pixels.copy()
            filtered[:, 1:] = pixels[:, 1:]-pixels[:, :-1]
            block = zstandard.ZstdCompressor(level=1, write_checksum=True).compress(frame[:e.HEADER.size]+filtered.tobytes())
            compressed.extend(struct.pack('<I', len(block))+block)
        p.write_bytes(compressed)

    def test_compressed_roundtrip(self):
        original = list(e.frames(self.src))
        self.compress_capture()
        self.assertEqual(list(e.frames(self.src)), original)
        self.test_roundtrip_bag_and_png()

    def test_checksum_corruption(self):
        self.compress_capture()
        p = self.src/'frames.bin'
        data = bytearray(p.read_bytes()); data[-1] ^= 1; p.write_bytes(data)
        with self.assertRaisesRegex(ValueError, 'checksum'):
            e.validate(self.src, 0)

    def test_normalized_mono_export_counts_both_kinds_of_drops(self):
        import zstandard
        from rosbags.highlevel import AnyReader
        (self.src/'calibration.yaml').unlink()
        meta = dict(schema='tidesense-dataset-v3', complete=True, camera_count=1, pairs=3,
                    imu_samples=41, camera_gap_limit_ns=250000000,
                    dropped_frames=2, dropped_capture_frames=1, dropped_queue_frames=1)
        (self.src/'metadata.yaml').write_text(yaml.safe_dump(meta))
        codec = zstandard.ZstdCompressor(write_checksum=True)
        with (self.src/'frames.bin').open('wb') as stream:
            stream.write(b'TIDESENSE_ZST_V1\n')
            for i, (sequence, reference) in enumerate(((1, 0xffffffff), (2, 1), (4, 3))):
                stamp = 1000000000+i*50000000
                header = e.HEADER.pack(0x54444341, 1, 640, 400, sequence, stamp, 0, reference, 0, 1, 0)
                packet = codec.compress(header + bytes(e.PIXELS))
                stream.write(struct.pack('<I', len(packet)) + packet)
        out = self.root/'mono'
        report = e.export(self.src, out, write_bag=True)
        self.assertEqual((report['dropped_capture_frames'], report['dropped_queue_frames']), (1, 1))
        self.assertTrue((out/'mav0/cam0/data/1000000000.png').is_file())
        self.assertFalse((out/'mav0/cam1').exists())
        with AnyReader([out/'dataset.bag']) as reader:
            self.assertEqual({c.topic for c in reader.connections}, {'/cam0/image_raw', '/imu0'})

        meta['dropped_capture_frames'] = 0
        (self.src/'metadata.yaml').write_text(yaml.safe_dump(meta))
        with self.assertRaisesRegex(ValueError, 'drop count'):
            e.validate(self.src, 0)

    def test_reject_truncation(self):
        p = self.src/'frames.bin'
        with p.open('r+b') as f:
            f.truncate(p.stat().st_size-1)
        with self.assertRaisesRegex(ValueError, 'Truncated'):
            e.export(self.src, self.root/'bad')
        self.assertFalse((self.root/'bad').exists())

    def test_reject_imu_gap(self):
        p = self.src/'imu.csv'; lines = p.read_text().splitlines(True); del lines[5]
        p.write_text(''.join(lines))
        with self.assertRaisesRegex(ValueError, 'IMU gap'):
            e.validate(self.src, 0)

    def test_reject_incomplete(self):
        (self.src/'INCOMPLETE').touch()
        with self.assertRaisesRegex(ValueError, 'incomplete'):
            e.validate(self.src, 0)

    def test_no_calibration_and_raw_time(self):
        (self.src/'calibration.yaml').unlink()
        out = self.root/'raw'
        report = e.export(self.src, out)
        self.assertEqual(report['camera_offset_ns'], 0)
        self.assertFalse(report['schur_replay_ready'])
        self.assertFalse((out/'replay.yaml').exists())

    def test_other_resolutions_bag_and_png(self):
        import numpy as np
        import zstandard
        from rosbags.highlevel import AnyReader
        (self.src/'calibration.yaml').unlink()
        for width, height in ((640, 480), (1280, 800)):
            with self.subTest(resolution=(width, height)):
                pixels = np.arange(width * height, dtype=np.uint8).reshape(height, width)
                pair = np.concatenate((pixels, 255-pixels), axis=0)
                residual = pair.copy()
                residual[:, 1:] = pair[:, 1:] - pair[:, :-1]
                with (self.src/'frames.bin').open('wb') as f:
                    f.write(b'TIDESENSE_ZST_V1\n')
                    for i in range(3):
                        t = 1000000000+i*50000000
                        header = e.HEADER.pack(0x54444341, 1, width, height, i+1, t, t+2000000, i+10, i+10, 1, 0)
                        block = zstandard.ZstdCompressor(write_checksum=True).compress(header+residual.tobytes())
                        f.write(struct.pack('<I', len(block))+block)
                out = self.root/f'export-{width}-{height}'
                report = e.export(self.src, out, write_bag=True)
                self.assertEqual(report['resolution'], [width, height])
                png = (out/'mav0/cam0/data/1000000000.png').read_bytes()
                self.assertEqual(struct.unpack_from('>II', png, 16), (width, height))
                with AnyReader([out/'dataset.bag']) as reader:
                    count = 0
                    for conn, _, raw in reader.messages():
                        if conn.topic == '/imu0': continue
                        image = reader.deserialize(raw, conn.msgtype)
                        self.assertEqual((image.width, image.height, image.step), (width, height, width))
                        expected = pixels if conn.topic == '/cam0/image_raw' else 255-pixels
                        self.assertEqual(bytes(image.data), expected.tobytes())
                        count += 1
                    self.assertEqual(count, 6)

    def test_offset_requires_imu_coverage(self):
        with self.assertRaisesRegex(ValueError, 'bracket'):
            e.export(self.src, self.root/'bad', offset_override=100000000)

    def test_reject_calibration_resolution_mismatch(self):
        path = self.src/'calibration.yaml'
        config = yaml.safe_load(path.read_text())
        config['cameras'][1]['camera']['image_height'] = 480
        path.write_text(yaml.safe_dump(config))
        with self.assertRaisesRegex(ValueError, 'Calibration dimensions'):
            e.export(self.src, self.root/'bad')
        self.assertFalse((self.root/'bad').exists())

    def test_legacy_configuration_requires_explicit_migration(self):
        path=self.src/'calibration.yaml'
        config=yaml.safe_load(path.read_text())
        del config['imu_params']['input_domain']
        path.write_text(yaml.safe_dump(config))
        with self.assertRaisesRegex(ValueError, 'input domain'):
            e.export(self.src,self.root/'bad')
        self.assertFalse((self.root/'bad').exists())
        report=e.export(self.src,self.root/'recalibration',offset_override=0,write_bag=True)
        self.assertFalse(report['schur_replay_ready'])
        self.assertTrue((self.root/'recalibration/dataset.bag').exists())
        self.assertFalse((self.root/'recalibration/replay.yaml').exists())

if __name__ == '__main__':
    unittest.main()
