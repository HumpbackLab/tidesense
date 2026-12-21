[English](#english)

# DATA 分区自动扩容

整卡镜像已包含扩容工具。首次启动时，系统在挂载前检查 ext4，将 DATA 扩至卡尾，BOOT 和 ROOTFS 保持不变。成功后自动跳过。单独构建用 `scripts/sd-grow/build.sh`。

仅支持 TideSense 三分区 MBR 布局。工具先备份到 `/etc/tidesense-mbr.before-grow`。若克隆到更大的卡后已有备份，或控制台提示扩容失败，先检查分区表和文件系统。

**仅在 DATA 未挂载时执行 `/sbin/auto-grow-data`。扩容后恢复旧分区表会截断文件系统。**

## English

The SD image includes the growth tool. On first boot it checks ext4 before mounting and extends DATA to the end of the card. BOOT and ROOTFS stay unchanged. Later boots skip completed growth. To build separately, run `scripts/sd-grow/build.sh`.

Only the TideSense three-partition MBR layout is supported. The tool saves `/etc/tidesense-mbr.before-grow` before writing. Inspect the partition table and filesystem if an existing backup blocks growth after cloning or the console reports failure.

**Run `/sbin/auto-grow-data` only with DATA unmounted. Restoring the old partition table after growth truncates the filesystem.**
