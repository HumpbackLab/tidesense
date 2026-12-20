"""Inspect original TideSense MJPEG, or read a DirectShow camera through FFmpeg."""
import argparse
from contextlib import ExitStack
import json
import shutil
import subprocess
import time
import threading

from decode import iter_jpegs, metadata


def inspect(stream, *, live=False, preview=False, save=None, seconds=0, display_fps=60, replay_fps=0):
    if preview:
        import cv2
        import numpy as np

    count = missing = total = max_gap = max_size = pair_alerts = 0
    first = last = started = None
    next_display = 0
    for jpeg in iter_jpegs(stream):
        now = time.perf_counter()
        item = metadata(jpeg)
        if not item['event_image'] or item['camera_hz'] != 210 or not item.get('fsin_ns'):
            raise ValueError('Expected original events210 MJPEG with FSIN timestamps')
        if first is None:
            first, started = item, now
        if last:
            step = item['frame_seq'] - last['frame_seq']
            gap = item['fsin_ns'] - last['fsin_ns']
            if step <= 0 or gap <= 0:
                raise ValueError('Repeated or out-of-order FSIN sequence/timestamp')
            missing += step - 1
            max_gap = max(gap, max_gap)
        last = item
        count += 1
        total += len(jpeg)
        max_size = max(max_size, len(jpeg))
        pair_alerts += bool(item['flags'] & 8)
        if save:
            save.write(jpeg)
        if preview and (replay_fps or now >= next_display):
            if replay_fps:
                time.sleep(max(0, started + (count - 1) / replay_fps - now))
            image = cv2.imdecode(np.frombuffer(jpeg, np.uint8), cv2.IMREAD_GRAYSCALE)
            if image is None or image.shape != (400, 1280):
                raise ValueError('Invalid MJPEG image or unexpected resolution')
            cv2.imshow('TideSense events210 | Q to stop', image)
            next_display = now + 1 / display_fps
            if cv2.waitKey(1) & 255 in (27, ord('q')):
                break
        if live and count % 1050 == 0:
            print(f'{count} frames, {(count-1)/(now-started):.2f} fps, {missing} sequence gaps', flush=True)
        if seconds and now - started >= seconds:
            break
    if count < 2:
        raise ValueError('Need at least two frames')
    elapsed = (last['fsin_ns'] - first['fsin_ns']) / 1e9
    report = dict(frames=count, missing_sequences=missing,
                  fsin_hz=round((last['frame_seq'] - first['frame_seq']) / elapsed, 3),
                  delivered_fps=round((count - 1) / elapsed, 3),
                  longest_gap_ms=round(max_gap / 1e6, 3),
                  skipped_delta=last['skipped_frames'] - first['skipped_frames'],
                  frames_with_pair_drop_flag=pair_alerts,
                  last_exposure_us=last['exposure_ns'] / 1000,
                  mean_bytes=round(total / count), peak_bytes=max_size)
    if live:
        report['host_fps'] = round((count - 1) / (now - started), 3)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--file', help='Read a raw .mjpg instead of the camera')
    parser.add_argument('--device', default='UVC Camera')
    parser.add_argument('--seconds', type=float, default=30)
    parser.add_argument('--save', help='Save original MJPEG to a new file')
    parser.add_argument('--preview', action='store_true', help='Show the stereo stream while checking every frame')
    parser.add_argument('--display-fps', type=int, default=60, help='Live preview limit, 1 to 210')
    parser.add_argument('--replay-fps', type=int, default=0, help='Show every frame from --file at this rate')
    args = parser.parse_args()
    if not 1 <= args.display_fps <= 210 or not 0 <= args.replay_fps <= 210:
        parser.error('Invalid frame rate')
    if args.replay_fps:
        if not args.file:
            parser.error('--replay-fps requires --file')
        args.preview = True
    with ExitStack() as stack:
        output = stack.enter_context(open(args.save, 'xb')) if args.save else None
        if args.file:
            stream = stack.enter_context(open(args.file, 'rb'))
        else:
            if args.seconds <= 0:
                parser.error('--seconds must be positive')
            ffmpeg = shutil.which('ffmpeg')
            if not ffmpeg:
                import imageio_ffmpeg
                ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
            command = [ffmpeg, '-nostdin', '-loglevel', 'warning', '-f', 'dshow',
                       '-video_size', '1280x400', '-framerate', '210', '-vcodec', 'mjpeg',
                       '-i', 'video=' + args.device, '-map', '0:v:0', '-c:v', 'copy',
                       '-f', 'mjpeg', 'pipe:1']
            process = stack.enter_context(subprocess.Popen(command, stdout=subprocess.PIPE, bufsize=65536))
            stack.callback(process.terminate)
            watchdog = threading.Timer(args.seconds + 15, process.kill)
            watchdog.daemon = True
            watchdog.start()
            stack.callback(watchdog.cancel)
            stream = process.stdout
        if args.preview:
            import cv2
            stack.callback(cv2.destroyAllWindows)
        report = inspect(stream, live=not args.file, preview=args.preview, save=output,
                         seconds=0 if args.file else args.seconds, display_fps=args.display_fps,
                         replay_fps=args.replay_fps)
        if not args.file and process.poll() not in (None, 0):
            raise RuntimeError('DirectShow capture stopped or timed out')
        print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
