# VCHIQ userspace decoupling experiment

Scope: experimental branch only. Preserve the S0-S5 kernel module, its build and deployment. No changes to production permissions, firmware, kernel or collector. Not a replacement release.

## D01/D02 evidence (2026-12-13)

Target: Raspberry Pi 4, Debian 13 arm64, 6.12.121+deb13-arm64 (6.12.121-1), firmware 2025-04-30T13:33:39 (boot journal). User-reported on-host evidence:

- CONFIG_RASPBERRYPI_FIRMWARE=y, BCM2835_MBOX=y, BCM_VIDEOCORE=y, BCM2835_VCHIQ=m, VCHIQ_CDEV=y, COMPAT=y.
- /dev/vchiq: char 10:260, root:root 0600; sysfs /sys/devices/platform/soc/fe00b840.mailbox/misc/vchiq; bound to bcm2835_vchiq.
- Native vchiq.ko.xz; references from snd_bcm2835, bcm2835_mmal_vchiq, bcm2835_v4l2.
- Existing /sys/kernel/raspi-throttled/throttled absent after kernel change (cause not independently proven).
- D02.T01 Python ctypes direct ioctl: pointer 8, config 20, get_config 16, pointer offset 8, ioctl 0xc010c40a; open, GET_CONFIG, close successful, RC=0.
- Driver reported 4088 max message, 4088 bulk threshold, 4 outstanding bulks, 4096 services, version 8/min 3.
- D02.T02: kernel journal no entries in five-minute window; module references and permissions unchanged.
- This proves native userspace GET_CONFIG on this host, not GCMD availability, cross-kernel runtime equivalence or absence of all side effects.

## Source evidence

- Linux v6.12: https://github.com/torvalds/linux/tree/v6.12/drivers/staging/vc04_services/interface/vchiq_arm (vchiq_ioctl.h blob 17550831f86cb9b1fdd7231875593aa2bcd47833; vchiq_dev.c d41a4624cc92c39eafa1bfdb229b15c3c21ff6aa; vchiq_core.c 1f94db6e0cd984847207a2b3668af1326ac77820).
- Linux v6.19 ioctl header: https://github.com/torvalds/linux/blob/v6.19/drivers/platform/raspberrypi/vchiq-interface/vchiq_ioctl.h (blob d0c759f6d8ea79e43247048f8b3903df67dd84c8). Relevant declarations match v6.12; runtime compatibility remains untested.
- Raspberry Pi legacy userland: https://github.com/raspberrypi/userland/tree/master/interface/vmcs_host (vc_vchi_gencmd.c blob 2da81a46eee73deb2ef18f5c3c4e273f0d5ceeb0; vc_gencmd_defs.h).
- https://github.com/raspberrypi/userland/blob/master/interface/vchiq_arm/vchiq_lib.c (blob 133d5ca653b7336ffb751cbf35d258addb4839e0).

GCMD FOURCC 0x47434d44, service version/min 1, client is_open=1/is_vchi=1. Fixed get_throttled request is 13 ASCII bytes plus NUL; response starts with four-byte firmware status followed by text. No request is sent in A01-A02. Validate status, framing, and uint32 conversion separately in later steps. Firmware history semantics still open. VCHIQ max message and legacy GCMD 4092-byte buffer are distinct.

## Phase gates

| Stage | Scope | Status |
|---|---|---|
| D01 | Kernel interface and target preflight | source + host evidence complete |
| D02 | Legacy GCMD source and native ioctl probe | source + host evidence complete |
| D03.A01 | Freeze GET_CONFIG ABI subset | implementation; CI pending |
| D03.A02 | C offline report and host GET_CONFIG | implementation; host pending |
| D03.A03 | CONNECT | pending |
| D03.A04 | GCMD service lifecycle | pending |
| D03.A05 | Completion event / CLOSE_DELIVERED | pending |
| D03.A06-A09 | Query, parse, timeout, build and host regression | pending |
| D03.B | Single-thread minimization | pending |
| D04 | Compare with matching kernel module including sticky semantics | pending |
| D05 | Product and collector integration | pending |
| D06 | Same binary across kernel versions | pending |

Only GET_CONFIG ABI is frozen here; other declarations must be audited when introduced. No version advertisement yet: LIB_VERSION/CONNECT belong to subsequent lifecycle stages. Do not claim complete client from this scaffold.

## Build and test

Native Debian arm64 with GCC, libc development headers, make and binutils; no exact kernel headers, no Raspberry Pi userland libraries. Default static libc linkage; inspect ELF and dependencies in CI. Hosted runner must not open /dev/vchiq.

    make -C experiments/vchiq clean all check

After trusted artifact download and checksum verification on the target, run as ordinary user first:

    sha256sum -c SHA256SUMS
    ./gcmd-reference --abi

Then run only with explicit administrator authorization:

    sudo /usr/bin/timeout --kill-after=2s 10s ./gcmd-reference --probe
    echo "RC=$?"
    sudo journalctl -k -b --since '5 minutes ago' --no-pager
    /usr/sbin/lsmod | grep '^vchiq'
    ls -l /dev/vchiq

Expected config matches the D02 baseline on the same driver. --probe opens and closes a temporary kernel instance; it does not issue CONNECT, LIB_VERSION, GCMD or firmware requests. A timeout is an external guard, not a guarantee of interrupting all kernel waits. No chmod, udev edits, module unload or persistent install. Any failure or new kernel anomaly blocks progression.
