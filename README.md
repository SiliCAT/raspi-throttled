# raspi-throttled

## 项目设计与实现状态

- 设计基线：v0.0.1（2026-11-29）
- 阶段：S2 收尾 / S3 — 编译及静态验收
- 状态：S2 首轮构建环境验收通过；镜像 digest 已固化，待固定环境回归及 S3 产物验收；尚未实机验证
- 首个目标平台：Raspberry Pi 4 / Debian 13 (trixie) / arm64

## 1. 背景与目标

在保持 Debian 官方 rootfs、官方通用 ARM64 内核及现有 Raspberry Pi 启动固件不变的前提下，补足树莓派固件报告的欠压、频率受限、Throttling 和软温度限制状态，特别是历史锁存状态的只读访问能力。

项目只提供一个极小的 Linux 内核模块，将既有 VideoCore 固件事实发布到只读 sysfs。它不是 vcgencmd 的通用替代品，也不是 Prometheus Exporter，不参与硬件控制、保护、恢复或业务裁定。

动机：现有 Debian 主机已经可通过 thermal/hwmon 和 cpufreq 获取 SoC 温度、CPU 频率，但没有开放完整的固件 Throttled 状态。普通 CPU 动态调频不能等同于固件异常降频。为此不应更换已经承载 NFS Root、ZFS、LVM、Incus 等业务的内核体系。

## 2. 实机调查结论（已确认）

目标机运行 Debian 官方内核，而非 Raspberry Pi OS 内核。

| 项目 | 实测值 |
|---|---|
| 架构 | aarch64（Debian arm64） |
| Kernel release | `6.12.107+deb13-arm64` |
| Debian 内核及 Headers 软件包版本 | `6.12.107-1` |
| Firmware | `raspi-firmware 1.20240424+ds-6` |
| Kernel Headers | 已安装；build 符号链接有效路径已存在 |
| `CONFIG_RASPBERRYPI_FIRMWARE` | y |
| `CONFIG_BCM2835_MBOX` | y |
| `CONFIG_BCM2835_VCHIQ` | m；存在 /dev/vchiq |
| `CONFIG_ARM_RASPBERRYPI_CPUFREQ` | m；cpufreq 已正常工作 |
| `CONFIG_SENSORS_RASPBERRYPI_HWMON` | not set；无 raspberrypi-hwmon.ko |
| `CONFIG_HWMON` | y；cpu_thermal 可用 |
| `CONFIG_MODULES` / `CONFIG_MODVERSIONS` | y / y |
| `CONFIG_MODULE_SIG` / `CONFIG_MODULE_SIG_FORCE` | y / not set |
| `sig_enforce` / Lockdown | N / none |
| 本机编译环境 | Make 4.4.1；GCC 未安装 |
| 用户态固件接口 | 无 /dev/vcio 或 /dev/vcio_gencmd |
| APT | 当前 Debian 软件源未找到 raspi-utils、raspi-utils-core、libraspberrypi-bin |

现有平台设备：

```text
/sys/devices/platform/soc/soc:firmware/raspberrypi-hwmon
modalias: platform:raspberrypi-hwmon
```

目标 Headers 的 `Module.symvers` 已确认以下 GPL 导出符号：

| Symbol | CRC（仅适用于本次目标 ABI） |
|---|---|
| rpi_firmware_property | 0x50c2ae54 |
| rpi_firmware_property_list | 0x2cc495c5 |
| rpi_firmware_put | 0x063e9296 |
| rpi_firmware_find_node | 0x1378139c |
| rpi_firmware_get | 0x380c8361 |

Linux v6.12 的固件驱动在 GET_THROTTLED 调用返回成功后注册 raspberrypi-hwmon 平台设备。该调用只检查整包状态，目标固件的 tag 应答由本模块逐次校验，并留待 S4 实机确认。

## 3. 技术路线与取舍

| 路线 | 结论 |
|---|---|
| 新版 vcgencmd（raspberrypi/utils） | 依赖 /dev/vcio_gencmd 或 /dev/vcio；当前缺失，不采用 |
| 旧版 vcgencmd（raspberrypi/userland） | /dev/vchiq 存在，但旧库与 ARM64 ABI 兼容性未验证；不采用 |
| 原版 raspberrypi-hwmon | 可提供欠压报警及内核事件，但不发布完整固件位图；作为独立可选能力 |
| 移植通用 vcio 驱动或更换内核 | 开放范围及维护成本超出需求；不采用 |
| 独立只读模块 | 首选；只封装一个固定固件查询 |

Debian 已有启用 ARM64 raspberrypi-hwmon 的相关讨论（Bug #1153758、MR !2173）；是否进入 trixie 稳定内核尚未确认。即使日后启用，也不当然替代本项目的完整位图功能。

## 4. 固件协议与数据语义

- Property interface：VideoCore Mailbox Property Interface
- Tag：`RPI_FIRMWARE_GET_THROTTLED`（`0x00030046`）
- API：`rpi_firmware_property_list()`，请求只包含一个固定 tag。
- Header：`include/soc/bcm2835/raspberrypi-firmware.h`
- Payload：32 位无符号整数（u32），输入初始化为 0，目标为非清除式查询。

| 当前状态位 | 历史锁存位 | 含义 |
|---|---|---|
| 0 / 0x00000001 | 16 / 0x00010000 | Under-voltage detected |
| 1 / 0x00000002 | 17 / 0x00020000 | ARM frequency capped |
| 2 / 0x00000004 | 18 / 0x00040000 | Currently / previously throttled |
| 3 / 0x00000008 | 19 / 0x00080000 | Soft temperature limit active / occurred |

其他位按原始值保留，不自行赋予语义。历史位仅表明固件记录过某种状态，不提供发生次数、起止时间或持续时长。

历史语义是 S4 的关键验证项：Raspberry Pi 固件存在 permanent 与 recent sticky 状态的区别；原版 Linux v6.12 hwmon 使用 0xffff 输入掩码轮询近期锁存状态。本项目不使用清除掩码。零输入查询是否与普通 vcgencmd get_throttled 的完整历史语义等价、重复读取是否保持锁存位，以及与原版 hwmon 并存时的影响，均需实机验证。不得在尚未验证时宣称永久保存或跨重启保留。

S1 核对了 v6.12 的固件 API 和上游 hwmon 实现。`rpi_firmware_property()` 只向调用方返回载荷，固件忽略 tag 时，整包仍可能成功，零输入便可能被误读为零状态。`rpi_firmware_property_list()` 保留 tag 应答头，模块校验 tag、本次应答标志及至少 4 字节的载荷长度。零输入符合不请求清除的设计，目标固件的历史位行为仍由 S4 验证。

## 5. 模块设计约束

调用路径：

```text
userspace (read)
    -> read-only sysfs
    -> raspi-throttled.ko
    -> existing Debian rpi_firmware_property_list()
    -> GET_THROTTLED
    -> VideoCore firmware
```

- C 语言，采用 GPL-2.0-only，满足 GPL 导出符号约束。
- 初始化持有固件平台设备引用，查找后释放设备树节点引用。设备缺失或固件驱动未就绪时加载返回 `-ENODEV`。sysfs 注册失败时回收已分配的资源并返回错误。
- 读取期间持设备锁，防止固件驱动在查询期间解绑；每次查询各自获取并释放固件引用。固件驱动的事务锁也会串行化底层邮箱事务。卸载先移除 sysfs 属性组并等待进行中的回调，再释放设备引用。
- 仅允许固定 GET_THROTTLED 查询，禁止任意命令、写入、清除锁存位及硬件控制。
- 每次 sysfs `show` 发起查询。sysfs 可分段交付同一次读取的结果。模块没有后台轮询、定时器、跨请求缓存或常驻用户态服务。
- 只读 sysfs 路径为 `/sys/kernel/raspi-throttled/throttled`，权限 `0444`。成功读取输出完整八位十六进制数及换行，例如 `0x00000000`。
- 读取透传邮箱 API 的错误；固件驱动不可用返回 `-ENODEV`，tag 未应答返回 `-EOPNOTSUPP`，tag 不匹配或载荷过短返回 `-EIO`。
- 不修改内核源码、设备树、固件、initramfs；不新增字符设备、不引入 Raspberry Pi OS 软件源。
- 通过 `/sys/kernel` 下的命名属性组发布接口，不注册平台驱动，也不占用原版 hwmon 设备的绑定。
- 安装、停用或卸载不应改变原有业务配置或固件控制策略。外部模块存在内核级故障风险及 taint，不能宣称零侵入或零风险。
- 预计 C 源码约 60–120 行，仅为复杂度估算，不作为牺牲正确性或错误处理的硬性上限。

## 6. 构建与交付

首选 GitHub Actions 原生 ARM64 Hosted Runner（`ubuntu-24.04-arm`）+ Debian Trixie arm64 容器 + Debian GCC 14 / Kbuild。无需 QEMU 或传统 amd64 到 ARM64 交叉编译；生产主机不安装 GCC 或 DKMS。

首期仅支持：

```text
ARCH=arm64
KVER=6.12.107+deb13-arm64
KPKGVER=6.12.107-1
```

构建原则：

- 严格使用目标内核精确版本的官方 Headers、配套 common headers、kbuild 与 Module.symvers；不使用 Runner 正在运行的 Ubuntu 内核 Headers，不以任意 6.12 源码替代。
- 使用固定 Debian Snapshot（snapshot.debian.org）时间点或经验证的等价软件包归档；已通过 S2 首轮验证，固定时间点为 `20260901T000000Z`。记录来源和版本；不得自动回退到最新内核。构建容器及 Actions 依赖应固定可追溯版本，尽可能固定 digest/commit。
- 标准外部模块 Kbuild：`make -C /usr/src/linux-headers-$KVER M="$PWD" ARCH=arm64 CC=gcc-14 modules`。
- 构建后校验 ELF 架构、完整 vermagic、实际引用符号版本及模块元信息；本次五个固件接口 CRC 为目标机交叉核对证据，不硬编码为其他 ABI 的通用值。
- 交付独立 `raspi-throttled.ko`、SHA256SUMS、构建信息（源码 commit、目标 ABI、软件包及工具链版本）。
- 后续可用 matrix 支持多个显式目标 ABI；每个 ABI 独立构建、校验、命名及交付。SHA256 只能验证完整性，不能独立证明来源可信。
- CI 仅验证构建与静态信息；不能在普通 ARM64 云 Runner 上证明 Raspberry Pi 固件查询或模块加载可用。

预计目录：

```text
README.md
raspi-throttled.c
Makefile
LICENSE
.github/workflows/build.yml
install.sh
uninstall.sh
validate.sh
```

S1 已提供 `raspi-throttled.c`、外部模块 `Makefile` 和 `LICENSE`。S2/S3 工作流已实现；部署工具仍由后续阶段交付。

### 6.1 S2 实测证据（2026-12-01）

- [Actions Run #1](https://github.com/SiliCAT/raspi-throttled/actions/runs/46628906604) 成功，运行环境为 `ubuntu-24.04-arm`。
- 主归档及 security 归档均固定于 `20260901T000000Z`；签名验证和依赖安装通过，无滚动源回退。
- 精确 headers、common、kbuild、image 四包均为 `6.12.107-1`，来自 Debian security 归档。
- GCC 软件包 `14.2.0-19`，Make `4.4.1-2`；Headers 路径、kernel.release、modpost 及 Module.symvers 检查通过。
- 第 2 节五个固件接口 CRC 和 GPL 导出属性与实际目标机证据完全一致。
- 验证所得容器镜像已固化：`debian@sha256:8aa5a7bf5a1955bddbe7d74fcdd0b91ab30e74362a8b73af672b0481b35b44a0`。首轮使用 tag 解析此 digest；固定 digest 后的回归由 S3 工作流同时执行。
- slim 容器的 man 手册缺失、内核包 postinst 的 initramfs 压缩回退 gzip 均不影响构建环境预检，不是生产交付物。

### 6.2 S3 工作流及退出条件

同一固定容器内执行 S2 回归、Kbuild 编译和静态验收，避免重复安装环境。仅复制已检出的 C 源和 Makefile 到独立临时目录；不修改生产机，不调用 insmod。

- ELF64、little endian、AArch64、REL；模块名、GPL 许可证及 description 符合设计。
- 完整 vermagic 与同一精确 Debian 内核镜像中的官方模块逐字比较。
- 使用 modprobe 的静态版本信息读取功能检查实际 .ko 中全部版本化引用 CRC，与目标 Module.symvers 逐项匹配，并要求 module_layout 及 C 源实际使用的四个固件接口均存在。
- 校验通过后上传 ABI 和实际源码 commit 命名的 Actions Artifact，内含 raspi-throttled.ko、SHA256SUMS、build-info.txt、elf-header.txt、modinfo.txt、vermagic.txt、modversions.txt。保留 30 天，不自动发布 Release。
- checkout 与 upload-artifact 固定完整 commit SHA；记录实际检出的源码 commit、容器 digest、Snapshot、工具链及 dpkg 软件包清单。
- S3 通过须以实际运行日志、静态验收输出与 Artifact 为证据；不将代码提交本身视为验收成功。

## 7. 部署及验收约束

S4 首次测试采用手动、可撤销的方式，核对目标内核、来源、校验值和 vermagic 后再执行 `insmod`；读取 sysfs；查看 kernel journal；测试后 `rmmod raspi_throttled`。测试时不配置开机自动加载；考虑生产节点的存储业务，安排合适测试窗口，不强制制造欠压或过热。

验收项：

- 模块加载后只出现预期的只读接口；正常读取符合格式，查询失败可辨识。
- 验证固定 tag 与零输入；重复/并发读取、反复加载卸载及异常路径，检查内核日志、资源释放和系统稳定性。
- 验证历史位不被本项目清除；如缺乏自然异常样本或独立对照，保留为未验证，不伪造测试通过。
- 在原版 raspberrypi-hwmon 可用的环境中验证并存影响（非首期目标机必备条件）。
- 不引入内核异常、固件控制行为、额外常驻任务；测试后可完全移除接口。
- 无签名强制仅为当前机实测状态，不承诺其他主机可加载；遇 ABI 或签名不匹配明确失败，禁止强制加载或关闭安全机制。

通过验收后才设计正式安装：目标 ABI 的 `/lib/modules/<KVER>/extra/`、depmod、可选 modules-load.d；安装/卸载脚本应幂等、范围明确，不碰其他模块。内核升级前先构建匹配产物。

## 8. 与 Observability 的边界

本项目只负责发布固件原始位图，不依赖 Prometheus、Grafana、node_exporter 或 metrics-http。

后续由独立用户态 Collector 解码当前四位及历史四位，使用既有指标通路发布；采集失败、模块不存在、无历史记录和当前正常必须严格区分。不把锁存位当作事件计数器。SoC 温度、CPU 频率及 PSI 继续使用原生 Linux 指标，不重复实现。

Dashboard 主线不等待本项目完成；首版使用已经具备的原生指标，固件状态区预留或标为未接入，不用零值代表健康。

## 9. 阶段推进及接续点

| 阶段 | 内容 | 当前状态 / 退出条件 |
|---|---|---|
| S0 | 设计目标与实机证据归档 | 本文；不包含实现及验收 |
| S1 | 最小 C 模块与 Kbuild | 已完成；已审核引用管理、接口、失败及并发语义 |
| S2 | GitHub Actions 构建环境 | 首轮通过；固定 digest 已提交，待回归确认 |
| S3 | 编译及静态验收 | 工作流已实现；待实际编译、静态检查及 Artifact 验收 |
| S4 | Raspi4 实机验证 | 待开始；手动加载、查询、卸载、历史语义与稳定性验证 |
| S5 | 正式交付及版本维护 | 待开始；安装卸载及升级 SOP |
| S6 | Observability 接入 | 待开始；独立 Collector 与 Dashboard |

当前接续点为固定 S2 环境回归及 S3 首轮自动化验收；成功后归档产物与证据，再进入 S4 验证目标固件的读取与历史位行为。

## 10. 接续参考

- [Linux v6.12 firmware driver](https://github.com/torvalds/linux/blob/v6.12/drivers/firmware/raspberrypi.c)
- [Linux v6.12 firmware header](https://github.com/torvalds/linux/blob/v6.12/include/soc/bcm2835/raspberrypi-firmware.h)
- [Linux v6.12 raspberrypi-hwmon](https://github.com/torvalds/linux/blob/v6.12/drivers/hwmon/raspberrypi-hwmon.c)
- [Raspberry Pi Mailbox Property Interface](https://github.com/raspberrypi/firmware/wiki/Mailbox-property-interface)
- [Raspberry Pi utils](https://github.com/raspberrypi/utils)
- [Raspberry Pi vcgencmd documentation](https://www.raspberrypi.com/documentation/computers/os.html#vcgencmd)
- [Debian Bug #1153758](https://bugs.debian.org/cgi-bin/bugreport.cgi?bug=1153758) / [MR !2173](https://salsa.debian.org/kernel-team/linux/-/merge_requests/2173)
- [Debian Snapshot](https://snapshot.debian.org/)
- [Linux Kbuild external modules](https://docs.kernel.org/kbuild/modules.html)
- [GitHub-hosted runners](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)

本文保存当前讨论的设计基线、实机事实和待验证项；参考项目的未来变更、软件包可用性及固件行为，以后续专项核验为准。
