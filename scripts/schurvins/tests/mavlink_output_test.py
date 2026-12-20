"""Run with the native test executable or qemu-aarch64 and a static A53 executable."""
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import termios

from pymavlink.dialects.v20 import common as mav


def run(config, mount='forward', success=True, frame='frd', serial=True):
    master, slave = os.openpty()
    try:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'mavlink.yaml'
            path.write_text(f'device: {os.ttyname(slave)}\n' + config)
            proc = subprocess.run([*sys.argv[1:], mount], timeout=10, capture_output=True,
                                  env=dict(os.environ, SCHUR_MAVLINK_CONFIG=str(path)))
            assert (proc.returncode == 0) == success, (proc.returncode, proc.stderr)
            os.set_blocking(master, False)
            data = bytearray()
            try:
                while True:
                    data.extend(os.read(master, 16384))
            except BlockingIOError:
                pass
            if not success:
                assert not data
                return []
            frame_id, *rows = proc.stdout.splitlines()
            assert frame_id.decode() == ('odom' if frame is None else 'odom_' + frame)
            ros = [tuple(map(float, row.split())) for row in rows]
            poses = [row for row in ros if row[1]]
            if not serial:
                assert not data and poses
                expected = {None: [1, 2, 3], 'frd': [2, 1, -3], 'flu': [2, -1, 3]}
                close(poses[0][2:5], expected[frame])
                if frame is not None:
                    close([abs(poses[0][5]), *poses[0][6:]], [1, 0, 0, 0])
                return poses
            tty = termios.tcgetattr(slave)
            assert tty[5] == termios.B115200
            assert not tty[2] & (termios.PARENB | termios.CSTOPB | termios.CRTSCTS)
            messages = mav.MAVLink(None).parse_buffer(data)
            assert [row[0] for row in poses] == [msg.time_usec for msg in messages]
            for row, msg in zip(poses, messages):
                close(row[2:], [msg.x, msg.y, msg.z, *msg.q])
            assert ros[-2] == (messages[-1].time_usec - 1000, 0)
            return messages
    finally:
        os.close(slave)
        os.close(master)


def close(actual, expected):
    assert len(actual) == len(expected)
    assert all(abs(a - b) < 1e-5 for a, b in zip(actual, expected)), (actual, expected)


if __name__ == '__main__':
    poses = run('enabled: false', frame=None, serial=False)
    close(poses[0][5:], [2**-0.5, 0, 0, 2**-0.5])
    for retired in ('imu_level', 'raw'):
        assert not run(f'enabled: false\noutput_frame: {retired}\nmount_rpy_deg: [0,0,0]', success=False)
    for frame in ('flu', 'frd'):
        run(f'enabled: false\noutput_frame: {frame}\nmount_rpy_deg: [0,0,0]', frame=frame, serial=False)
        assert not run(f'enabled: false\noutput_frame: {frame}', success=False)
        # Keep the same 90 degree installation rotation when changing output convention.
        for mode in ('visual', 'forward'):
            messages = run(f'enabled: true\noutput_frame: {frame}\nmount_rpy_deg: [0,0,90]', mode, frame=frame)
            sign = 1 if frame == 'flu' else -1
            for msg in messages:
                close([msg.x, msg.y, msg.z], [-1, -2*sign, 3*sign])
            close([abs(messages[0].q[0]), *messages[0].q[1:]], [1, 0, 0, 0])
            q = messages[-1].q
            close([x * math.copysign(1, q[0]) for x in q], [2**-0.5, 0, 0, -sign*2**-0.5])
    assert not run('enabled: false\noutput_frame: unknown', success=False)
    for mount, pitch in [('forward', 0), ('down', -90), ('visual', 0)]:
        messages = run(f'enabled: true\noutput_frame: flu\nmount_rpy_deg: [0,{pitch},0]', mount, frame='flu')
        assert len(messages) == (21 if mount == 'visual' else 41)
        for msg in messages:
            assert msg.frame_id == msg.child_frame_id == mav.MAV_FRAME_LOCAL_FLU
            close([msg.x, msg.y, msg.z], [2, -1, 3])
            if mount == 'visual':
                assert all(math.isnan(x) for x in (msg.vx, msg.vy, msg.vz))
            else:
                close([msg.vx, msg.vy, msg.vz], [5, -4, 6])
        close([abs(messages[0].q[0]), *messages[0].q[1:]], [1, 0, 0, 0])
        q = messages[-1].q
        close([x * math.copysign(1, q[0]) for x in q], [2**-0.5, 0, 0, -2**-0.5])
    assert not run('enabled: true', success=False)
    assert not run('enabled: true\nmount_rpy_deg: [0,0,0]\nbaud: 9600', success=False)
    assert not run('enabled: true\nmount_rpy_deg: [0,0,0]\nbaud: invalid', success=False)
    assert not run('enabled: true\nmount_rpy_deg: [0,181,0]', success=False)
    for mount, pitch, count in [('forward', 0, 40), ('down', -90, 40),
                                ('visual', 0, 20), ('full', 0, 30)]:
        messages = run(f'enabled: true\nsystem_id: 23\nmount_rpy_deg: [0,{pitch},0]', mount)
        assert len(messages) == count + 1, len(messages)
        for i, msg in enumerate(messages):
            assert msg.get_type() == 'ODOMETRY' and msg.get_seq() == i
            assert msg.get_srcSystem() == 23 and msg.get_srcComponent() == 197
            assert msg.frame_id == mav.MAV_FRAME_LOCAL_FRD and msg.child_frame_id == mav.MAV_FRAME_BODY_FRD
            assert msg.estimator_type == mav.MAV_ESTIMATOR_TYPE_VIO and msg.quality == 0
            assert math.isnan(msg.pose_covariance[0]) and math.isnan(msg.velocity_covariance[0])
            assert math.isnan(msg.rollspeed) and math.isnan(msg.pitchspeed) and math.isnan(msg.yawspeed)
            close([msg.x, msg.y, msg.z], [2, 1, -3])
            if i < count:
                period = {'visual': 50000, 'full': 5000}.get(mount, 25000)
                jitter = msg.time_usec - (1000000 + i*period)
                assert 0 <= jitter <= (4808 if mount == 'down' else 0) and msg.reset_counter == 0
                close([abs(msg.q[0]), *msg.q[1:]], [1, 0, 0, 0])
            else:
                assert msg.reset_counter == 1
                close([q * math.copysign(1, msg.q[0]) for q in msg.q], [2**-0.5, 0, 0, 2**-0.5])
            if mount == 'visual':
                assert all(math.isnan(x) for x in (msg.vx, msg.vy, msg.vz))
            else:
                close([msg.vx, msg.vy, msg.vz], [5, 4, -6] if i < count else [4, -5, -6])
    print('PASS: ROS/MAVLink timestamps, visual and predicted rates, CRC, shared FRD/FLU, mounts, loss and recovery')
