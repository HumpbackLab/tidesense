[English](#english)

# SG2002 A53 临时调频

**仅用于短时实验。** 1.10 GHz 实时测试异常退出，1.15 GHz 曾导致整板失联。当前限制为 1000–1100 MHz，步长 25 MHz。须能现场断电恢复，不要开机加载或循环延长超时。

先构建匹配的内核，在 SDK 根目录执行。

```sh
bash scripts/perf/clock-trial/build.sh
scp install/tidesense-clock-trial/tide_clock_trial.ko root@192.168.123.99:/mnt/data/
```

确认板端空闲，CPU 由 MPLL 驱动且两者均为 1 GHz。以 root 短测并恢复。

```sh
busybox insmod /mnt/data/tide_clock_trial.ko timeout_s=30
echo 1050 > /sys/module/tide_clock_trial/parameters/mhz
cat /sys/kernel/debug/clk/clk_a53/clk_rate
cat /sys/class/thermal/thermal_zone0/temp

echo 1000 > /sys/module/tide_clock_trial/parameters/mhz
busybox rmmod tide_clock_trial
cat /sys/kernel/debug/clk/clk_a53/clk_rate
```

超时或达到 70°C 会尝试恢复。内核卡死时保护失效，需断电重启。[实测记录](../VALIDATION.md)

## English

**Short tests only.** Live capture crashed at 1.10 GHz and the board became unreachable at 1.15 GHz. The module now allows 1000–1100 MHz in 25 MHz steps. Be ready to power-cycle the board. Never load at boot or repeatedly extend the timeout.

Build the matching kernel first. From the SDK root, run the following commands.

```sh
bash scripts/perf/clock-trial/build.sh
scp install/tidesense-clock-trial/tide_clock_trial.ko root@192.168.123.99:/mnt/data/
```

On an idle board, verify that MPLL drives the CPU and both start at 1 GHz. Run as root and restore the original rate.

```sh
busybox insmod /mnt/data/tide_clock_trial.ko timeout_s=30
echo 1050 > /sys/module/tide_clock_trial/parameters/mhz
cat /sys/kernel/debug/clk/clk_a53/clk_rate
cat /sys/class/thermal/thermal_zone0/temp

echo 1000 > /sys/module/tide_clock_trial/parameters/mhz
busybox rmmod tide_clock_trial
cat /sys/kernel/debug/clk/clk_a53/clk_rate
```

The module attempts to restore the clock on timeout or at 70°C. A kernel hang defeats this protection and requires a power cycle. [Measurements](../VALIDATION.md)
