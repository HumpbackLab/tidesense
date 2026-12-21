[English](#english)

# SchurVINS 传输开销测试

独立测量板端发送开销。先准备启用六项 NEON 优化的 GCC 11 `opt-all` 构建、板端回放数据和 `SSHPASS`。默认板端 `192.168.123.99`，接收端 `192.168.123.2:39281`。

从 SDK 根目录运行，将 `RESULTS_DIR` 换成实际结果目录。

```sh
python3 scripts/schurvins/bench/send-test/build.py
python3 scripts/schurvins/bench/send-test/run.py
python3 scripts/schurvins/bench/send-test/summarize.py RESULTS_DIR
```

[测试结果](VALIDATION.md)

## English

This isolated benchmark measures board-side transport costs. Prepare the GCC 11 `opt-all` build with all six NEON options, board replay data and `SSHPASS`. Defaults are `192.168.123.99` for the board and `192.168.123.2:39281` for the receiver.

Run from the SDK root and replace `RESULTS_DIR` with the run directory.

```sh
python3 scripts/schurvins/bench/send-test/build.py
python3 scripts/schurvins/bench/send-test/run.py
python3 scripts/schurvins/bench/send-test/summarize.py RESULTS_DIR
```

[Measurements](VALIDATION.md)
