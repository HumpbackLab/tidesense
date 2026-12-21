[English](#english)

# A53 与 C906 邮箱测试

用匹配的内核和 `rtos_cmdqu` 符号表构建 `cmdqu_probe.ko`，将模块复制到板端运行。普通固件需支持 echo。

```sh
/sbin/insmod ./cmdqu_probe.ko
dmesg | grep cmdqu_probe
/sbin/rmmod cmdqu_probe
```

只测 8 字节邮箱往返，不能据此估算传图耗时。[标量 LK 实验](VALIDATION.md) · [完整前端](../openvins/README-frontend.md)

## English

Build `cmdqu_probe.ko` against the matching kernel and `rtos_cmdqu` symbols. Copy the module to the board and run it with echo-capable firmware.

```sh
/sbin/insmod ./cmdqu_probe.ko
dmesg | grep cmdqu_probe
/sbin/rmmod cmdqu_probe
```

This measures an 8-byte mailbox round trip. Image transfers have different costs. [Scalar LK tests](VALIDATION.md) · [Full frontend](../openvins/README-frontend.md#english)
