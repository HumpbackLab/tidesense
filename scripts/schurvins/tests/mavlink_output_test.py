"""Run with the native test executable or qemu-aarch64 and a static A53 executable."""
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import termios

from pymavlink.dialects.v20 import common as mav


def run(config, mount='forward', success=True):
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
            if not data:
                return []
            tty = termios.tcgetattr(slave)
            assert tty[5] == termios.B115200
            assert not tty[2] & (termios.PARENB | termios.CSTOPB | termios.CRTSCTS)
            messages = mav.MAVLink(None).parse_buffer(data)
            ros = [tuple(map(int, row.split())) for row in proc.stdout.splitlines()]
            assert [stamp for stamp, valid in ros if valid] == [msg.time_usec for msg in messages]
            assert ros[-2] == (messages[-1].time_usec - 1000, 0)
            return messages
    finally:
        os.close(slave)
        os.close(master)


def close(actual, expected):
    assert len(actual) == len(expected)
    assert all(abs(a - b) < 1e-5 for a, b in zip(actual, expected)), (actual, expected)


if __name__ == '__main__':
    assert not run('enabled: false')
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
    print('PASS: ROS/MAVLink timestamps, visual and predicted rates, CRC, FRD, mounts, loss and recovery')
