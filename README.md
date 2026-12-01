# raspi-throttled

## 项目设计与实现状态

- 设计基线：v0.0.1（2026-11-29）
- 阶段：S5 收尾 / S6 — Observability 接入
- 状态：S2–S5 主动验收通过；正式 Release 待发布；开机自动加载与固件非零历史位留待自然观测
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

历史语义属于上游固件及长期自然观测范围：Raspberry Pi 固件存在 permanent 与 recent sticky 状态的区别；原版 Linux v6.12 hwmon 使用 0xffff 输入掩码轮询近期锁存状态。本项目不使用清除掩码。零输入查询是否与普通 vcgencmd get_throttled 的完整历史语义等价、重复读取是否保持锁存位，以及与原版 hwmon 并存时的影响，均保留为待观测项，不阻塞本项目的透明数据通路验收。不得在尚未验证时宣称永久保存或跨重启保留。

S1 核对了 v6.12 的固件 API 和上游 hwmon 实现。`rpi_firmware_property()` 只向调用方返回载荷，固件忽略 tag 时，整包仍可能成功，零输入便可能被误读为零状态。`rpi_firmware_property_list()` 保留 tag 应答头，模块校验 tag、本次应答标志及至少 4 字节的载荷长度。零输入符合不请求清除的设计，目标固件的非零历史位行为转入自然观测。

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
deploy.sh
lib/deploy-common.sh
```

S1 已提供 `raspi-throttled.c`、外部模块 `Makefile` 和 `LICENSE`。S2/S3 工作流及 S5 部署工具均已实现。

### 6.1 S2 实测证据（2026-12-01）

- [Actions Run #1](https://github.com/SiliCAT/raspi-throttled/actions/runs/46628906604) 成功，运行环境为 `ubuntu-24.04-arm`。
- 主归档及 security 归档均固定于 `20260901T000000Z`；签名验证和依赖安装通过，无滚动源回退。
- 精确 headers、common、kbuild、image 四包均为 `6.12.107-1`，来自 Debian security 归档。
- GCC 软件包 `14.2.0-19`，Make `4.4.1-2`；Headers 路径、kernel.release、modpost 及 Module.symvers 检查通过。
- 第 2 节五个固件接口 CRC 和 GPL 导出属性与实际目标机证据完全一致。
- 验证所得容器镜像已固化：`debian@sha256:8aa5a7bf5a1955bddbe7d74fcdd0b91ab30e74362a8b73af672b0481b35b44a0`。首轮使用 tag 解析此 digest；固定 digest 后的回归已在 S3 Run #3 成功。
- slim 容器的 man 手册缺失、内核包 postinst 的 initramfs 压缩回退 gzip 均不影响构建环境预检，不是生产交付物。

### 6.2 S3 工作流及退出条件

同一固定容器内执行 S2 回归、Kbuild 编译和静态验收，避免重复安装环境。仅复制已检出的 C 源和 Makefile 到独立临时目录；不修改生产机，不调用 insmod。

- ELF64、little endian、AArch64、REL；模块名、GPL 许可证及 description 符合设计。
- 完整 vermagic 与同一精确 Debian 内核镜像中的官方模块逐字比较。
- 使用 modprobe 的静态版本信息读取功能检查实际 .ko 中全部版本化引用 CRC，与目标 Module.symvers 逐项匹配，并要求 module_layout 及 C 源实际使用的四个固件接口均存在。
- 校验通过后上传 ABI 和实际源码 commit 命名的 Actions Artifact，内含 raspi-throttled.ko、SHA256SUMS、build-info.txt、elf-header.txt、modinfo.txt、vermagic.txt、modversions.txt。保留 30 天，不自动发布 Release。
- checkout 与 upload-artifact 固定完整 commit SHA；记录实际检出的源码 commit、容器 digest、Snapshot、工具链及 dpkg 软件包清单。
- S3 通过须以实际运行日志、静态验收输出与 Artifact 为证据；不将代码提交本身视为验收成功。

### 6.3 S3 实测证据（2026-12-01）

- [Run #3](https://github.com/SiliCAT/raspi-throttled/actions/runs/46630032861) 成功；固定 S2 环境回归通过，Kbuild CC、MODPOST、LD、BTF 均成功，无 C 编译、MODPOST 或链接警告。
- ELF64 / little endian / REL / AArch64；模块名 raspi_throttled，GPL v2，无额外模块依赖。
- 完整 vermagic 为 `6.12.107+deb13-arm64 SMP mod_unload modversions aarch64`，与官方 mbcache.ko.xz 一致。
- 实际模块 16 个版本化引用全部匹配，六个交付文件 SHA256 校验成功。
- [S3 Artifact](https://github.com/SiliCAT/raspi-throttled/actions/runs/46630032861/artifacts/15479032600)，源码 commit `f1b877cfbaf520d01da6d5236ec33c1d51476246`，ZIP SHA256 `126fbcbfe887e2a10273fe7d9a8f2baab0e9a26564ed635cb4a378d2ad58f515`。依据 CI 日志及 Artifact 元数据，非独立 ZIP 复算。
- Actions Node.js 20 运行时弃用警告不涉及 C 模块，后续维护组件版本。

## 7. 部署及验收约束

S4 首次测试采用手动、可撤销的方式，核对目标内核、来源、校验值和 vermagic 后再执行 `insmod`；读取 sysfs；查看 kernel journal；测试后 `rmmod raspi_throttled`。测试时不配置开机自动加载；考虑生产节点的存储业务，安排合适测试窗口，不强制制造欠压或过热。

验收项：

- 模块加载后只出现预期的只读接口；正常读取符合格式，查询失败可辨识。
- 验证固定 tag 与零输入；重复/并发读取、反复加载卸载及异常路径，检查内核日志、资源释放和系统稳定性。
- 本项目只验收固定查询、有效应答和原始状态值发布；非零历史位、清除及软重启行为保留为自然观测，不人为制造异常，不阻塞交付。
- 在原版 raspberrypi-hwmon 可用的环境中验证并存影响（非首期目标机必备条件）。
- 不引入内核异常、固件控制行为、额外常驻任务；测试后可完全移除接口。
- 无签名强制仅为当前机实测状态，不承诺其他主机可加载；遇 ABI 或签名不匹配明确失败，禁止强制加载或关闭安全机制。

### 7.1 S4 实机证据（2026-12-01）

目标 Raspi4 运行 Debian 6.12.107+deb13-arm64 / 6.12.107-1。用户实机报告：
- S4.01：S3 交付物 SHA256 全部匹配，完整 vermagic 一致，本机 Module.symvers 的实际 16 项 CRC 全部匹配；签名未强制，lockdown none。
- S4.02/03：insmod 成功；lsmod 报告 12288 字节；sysfs 0444，普通用户读取 0x00000000。
- S4.04/05：10 次间隔读取、4 进程各 10 次并发读取，全部成功。
- S4.06/07：卸载接口消失；5 轮加载、读取、卸载全部成功。
- S4.09/10：taint 13313 -> 13313；测试窗口 kernel journal 无新增记录；最终模块已卸载。
- S4 主动验收通过。所有实测状态值为零，不能据此证明非零状态、历史锁存、重启语义、失败注入或原版 hwmon 并存行为。上游物理状态判定不属于本模块业务。

### 7.2 S5 部署脚本

使用可信来源的解压 Artifact，或可信源码 checkout 与既有 S3 Artifact。先核对下载来源及 SHA256，再以 root 执行脚本。SHA256 本身不证明发布者身份。

```bash
# 在包含脚本和模块的新版 Artifact 解压目录中
sha256sum -c SHA256SUMS
sudo bash deploy.sh
bash validate.sh

# 或由源码 checkout 部署既有 S3 Artifact
sudo bash deploy.sh /path/to/extracted-artifact

# 幂等重新安装同一二进制
sudo bash install.sh /path/to/extracted-artifact

# 卸载当前 ABI，并取消本项目全局开机加载配置
sudo bash uninstall.sh
```

- install.sh：校验可信包中的模块和 build-info SHA256，解析元数据但不执行，核对运行 ABI、Debian 精确 image 包版本、完整 vermagic、模块身份；若本机存在 Module.symvers 则核对全部实际版本化引用。没有 Headers 时依赖 CI 证据与正常内核装载校验，不要求安装 GCC、DKMS 或 Headers。
- 安装路径仅 `/lib/modules/$(uname -r)/extra/raspi-throttled.ko`；执行 depmod 与正常 modprobe，查询成功后才创建 `/etc/modules-load.d/raspi-throttled.conf`。本模块配置文件带管理标记；拒绝覆盖非本项目格式的配置及不同二进制。重复安装相同文件可收敛；更换二进制须先显式卸载。不自动覆盖一个仅手动加载、无对应安装文件的模块。
- 失败时回退本次新增文件及本次加载，卸载失败保留模块文件并报错；不强制加载或卸载。脚本用 flock 串行化自身的安装/卸载操作；不防止管理员另行执行 modprobe/rmmod。
- uninstall.sh：仅处理当前 ABI 的指定模块和本项目全局自动加载文件，卸载失败不删除持久文件；不扫描或删除其它内核版本目录。精确路径为项目保留，禁止与其它手工安装混用。
- validate.sh：只读检查索引解析、模块身份、运行 ABI、持久加载配置及 sysfs 格式；不把非零位图判为失败。deploy.sh 是 install + validate 的部署入口，不额外引入服务。
- 不修改 initramfs、内核包、固件、其他模块或系统服务；不自动联网、不自动下载、不自动安装依赖。
- 内核升级：先准备并验收匹配新 ABI 的产物；本版脚本仅安装正在运行的 ABI，不支持预装未来内核。维护重启后重新部署匹配产物；全局 modules-load.d 在新 ABI 未部署时可能记录加载失败，计划升级前可先卸载当前模块，取消该配置。旧 ABI 文件保留时需另行明确清理。
- CI 将四个入口及公共 helper 打包进 ABI Artifact，并进行 Bash 语法检查及 SHA256 验证；CI 不运行实际安装/卸载。S5 主动实机部署验收已通过，见下节；开机自动加载须在后续计划维护重启验证。正式 Release 尚未创建。

### 7.3 S5 实机部署证据（2026-12-01）

- [Run #6](https://github.com/SiliCAT/raspi-throttled/actions/runs/46634350830) 全部通过，含五个 Bash 文件语法检查、精确 ABI 编译、静态验收及部署包上传。
- 实机使用 [Run #6 Artifact](https://github.com/SiliCAT/raspi-throttled/actions/runs/46634350830/artifacts/15480852504)，源码 commit `fd39dacd0b1784e690a2ad9e754bbffc417abf51`，ZIP SHA256 `af373bf36f6c29226dcba2695eea2c6aa5f2d10f02aa266ad2b605786ffcabbe`（GitHub 元数据，非独立复算）。
- S5.01/02：安装所需模块与 build-info SHA256 通过；本机实际引用 CRC 16/16 匹配；首次 deploy 成功。
- S5.03：重复 install、validate 成功。
- S5.04/05：卸载及重复卸载成功；确认 /sys/module/raspi_throttled、/sys/kernel/raspi-throttled、当前 ABI extra/raspi-throttled.ko 和 /etc/modules-load.d/raspi-throttled.conf 均已清理。
- S5.06/07：重新部署成功，模块索引指向当前 ABI 的 extra/raspi-throttled.ko，开机加载配置内容正确，lsmod 报告 12288 字节。
- S5.08：测试窗口 kernel journal 无新增记录；最终 validate 成功，固件值 0x00000000，保留正式安装和运行状态。
- [Run #7](https://github.com/SiliCAT/raspi-throttled/actions/runs/46634505251) 回归通过；与实机验收源码相比仅 README 有变化。
- 结论：S5 主动部署验收通过。异常中断、失败回退分支未实测；开机自动加载仅验证配置，尚未进行实际维护重启。正式发布时应优先使用上述实机验收包或明确区分新构建产物与实测二进制。


## 8. 与 Observability 的边界

本项目只负责发布固件原始位图，不依赖 Prometheus、Grafana、node_exporter 或 metrics-http。

后续由独立用户态 Collector 解码当前四位及历史四位，使用既有指标通路发布；采集失败、模块不存在、无历史记录和当前正常必须严格区分。不把锁存位当作事件计数器。SoC 温度、CPU 频率及 PSI 继续使用原生 Linux 指标，不重复实现。

Dashboard 主线不等待本项目完成；首版使用已经具备的原生指标，固件状态区预留或标为未接入，不用零值代表健康。

## 9. 阶段推进及接续点

| 阶段 | 内容 | 当前状态 / 退出条件 |
|---|---|---|
| S0 | 设计目标与实机证据归档 | 本文；不包含实现及验收 |
| S1 | 最小 C 模块与 Kbuild | 已完成；已审核引用管理、接口、失败及并发语义 |
| S2 | GitHub Actions 构建环境 | 已完成；固定 digest 回归通过 |
| S3 | 编译及静态验收 | 已完成；Run #3、16 项 CRC、Artifact 通过 |
| S4 | Raspi4 实机验证 | 主动验收已完成；历史语义转入自然观测 |
| S5 | 正式交付及版本维护 | 主动部署验收已通过；待正式 Release，重启验证非阻塞 |
| S6 | Observability 接入 | 下一接续点；独立 Collector 与 Dashboard |

S5 主动验收已完成；合并主线后待正式 Release。S6 独立接入指标采集，不修改已验收的内核模块。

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
