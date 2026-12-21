[English](#english)

# TideSense perf 性能采样

`build_all` 已预装 perf。在板端以 root 运行，先用自带负载验证，再将 `your_program` 换成待测程序。

```sh
perf stat -e cycles,instructions -- /mnt/data/perf/perf-smoke
perf --buildid-dir /mnt/data/perf-cache record -F 99 -e cycles -g --call-graph fp \
    -o /mnt/data/perf.data -- your_program
perf --buildid-dir /mnt/data/perf-cache report --stdio -i /mnt/data/perf.data
```

采样文件和符号缓存都写入 DATA 分区。使用 `-fno-omit-frame-pointer` 编译待测程序以保留调用栈。[验证记录](VALIDATION.md) · [临时调频](clock-trial/README.md)

## English

`build_all` installs perf. Run as root on the board. Check the counters with the bundled workload, then replace `your_program` with the application to profile.

```sh
perf stat -e cycles,instructions -- /mnt/data/perf/perf-smoke
perf --buildid-dir /mnt/data/perf-cache record -F 99 -e cycles -g --call-graph fp \
    -o /mnt/data/perf.data -- your_program
perf --buildid-dir /mnt/data/perf-cache report --stdio -i /mnt/data/perf.data
```

Store both samples and the symbol cache on DATA. Compile the target with `-fno-omit-frame-pointer` for frame-pointer call stacks. [Validation](VALIDATION.md) · [Clock trial](clock-trial/README.md#english)
