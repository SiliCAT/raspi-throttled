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
| D03.A01 | Freeze GET_CONFIG ABI subset | accepted, Run #2 and host |
| D03.A02 | C offline report and host GET_CONFIG | accepted, Run #2 and host |
| D03.A03 | CONNECT | accepted, Run #3 and host |
| D03.A04 | GCMD service lifecycle | accepted, Run #4 and host |
| D03.A05 | Completion/event regression and safe negative tests | accepted, five host rounds |
| D03.A06 | Fixed query / raw response evidence | accepted, CI and host |
| D03.A07 | Strict parser and fail-closed normalized result | accepted, CI and host |
| D03.A08 | Receive deadline and offline error-path tests | accepted, including A09 host regression |
| D03.A09 | Full reference regression and remaining lifecycle error paths | accepted; reference frozen |
| D03.B | Single-thread minimization | B07 accepted; B08 selects B as conditional product candidate |
| D04 | Compare with matching kernel module including sticky semantics | D04.03/04/06 accepted; D04.05 nonzero evidence pending; zero-state results archived |
| D05 | Product and collector integration | pending |
| D06 | Same binary across kernel versions | pending |

GET_CONFIG ABI is accepted. A03 adds only LIB_VERSION, CONNECT and SHUTDOWN (native _IO requests 0xc410, 0xc400, 0xc401). Other declarations must be audited when introduced. A04 adds the service ABI and required close acknowledgement; no firmware command yet. Do not claim complete client from this scaffold.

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

## D03.A01-A02 acceptance (2026-12-13)

- Run #1 failed before compilation: fixed September snapshot libc6-dev deb13u3 vs base libc6 deb13u5.
- Run #2 https://github.com/SiliCAT/raspi-throttled/actions/runs/49130690865, commit ed9926a15239d0b6b3ed96cb309a457e8db41c25: December 12 snapshot, libc6/libc6-dev deb13u6, GCC 14.2.0-19, strict compile and offline ABI/CLI checks passed, ELF64 AArch64 static (no INTERP/NEEDED).
- Artifact 16682294385, ZIP SHA256 3f270288ba205ef1beb8f7b84c298182ebe4cd29e4c3e6dedd65471b10b46319 independently recomputed; all seven manifest entries match.
- Host binary 709528 bytes, SHA256 cb79ca295b56c0e81482c5b1ab408fb379bccb259bb783b10e986da5c7065c85 matches independently extracted CI binary.
- Host --abi RC=0; --probe RC=0, exact D02 configuration (4088/4088/4/4096/8/3); kernel journal no entries in five-minute window, vchiq module references and root:root 0600 unchanged. Acceptance limited to observed test window.

## D03.A03 CONNECT lifecycle

Review Linux v6.12 vchiq_dev.c cases LIB_VERSION, CONNECT, SHUTDOWN and vchiq_core.c vchiq_connect_internal. CONNECT may change shared transport state if not already connected; existing kernel clients may already have established it. SHUTDOWN applies to this file instance, not global driver unload. No services registered, so no completion thread or CLOSE_DELIVERED handshake needed in A03. Version 8 advertises modern close semantics for later phases, which must implement the handshake before registering services.

After downloading the new trusted artifact, verify its checksums and rerun --abi and --probe first. Then:

    sudo /usr/bin/timeout --kill-after=2s 10s ./gcmd-reference --connect
    echo "RC=$?"
    sudo journalctl -k -b --since '5 minutes ago' --no-pager
    /usr/sbin/lsmod | grep '^vchiq'
    ls -l /dev/vchiq

Expect LIB_VERSION, CONNECT, SHUTDOWN and close success, RC=0. No new kernel errors or permission/module reference changes. External timeout cannot guarantee termination of an uninterruptible kernel wait. Stop on any failure; do not retry automatically or unload/rebind the shared driver. No GCMD service creation or firmware command in this phase. CI never opens the device.

## D03.A03 acceptance (2026-12-13)

- Run #3 https://github.com/SiliCAT/raspi-throttled/actions/runs/49132064516 success, commit af40b2b66688a6a049572527e5e37185a21b15dc.
- Artifact 16683223930, ZIP SHA256 c1f6db0e441778993880e863f5e4647e790cc84a3298d55be761d5030e7b0379 independently verified, seven manifest entries match.
- Host binary 709600 bytes, SHA256 c1093b8f0f978faf6fe00bf249ae598e5a6d8100c5ea257b7cccb7b87b5485c5 matches artifact.
- Host --connect: GET_CONFIG exact baseline, LIB_VERSION, CONNECT, SHUTDOWN and close PASS; RC=0. Subsequent --abi and --probe RC=0; kernel journal no entries for 30 minutes; vchiq reference count 3 and device root:root 0600 unchanged. No assertion of all system side effects beyond observed evidence.

## D03.A04 GCMD open/close only

Sources: Linux v6.12 vchiq_dev.c CREATE_SERVICE, AWAIT_COMPLETION, CLOSE_SERVICE, CLOSE_DELIVERED; vchiq_core.c vchiq_open_service_internal; vchiq_arm.c service_callback/add_completion. Legacy userland vchiq_lib.c completion_thread and vchi_service_open, vc_gencmd_defs.h service version 1. Native AArch64 ABI audited and statically asserted.

The original client uses a completion thread before CREATE_SERVICE. In this narrow single-service test, start the thread after successful CREATE_SERVICE (the kernel waits for ACK/NAK internally) and before CLOSE_SERVICE. No user message is queued. VCHI mode delivers event records without message headers; a 4096-byte fallback buffer is provided for the reviewed 4088-byte payload limit. The worker acknowledges exactly one CLOSED event via CLOSE_DELIVERED; OPENED is optional. Unexpected events or failure are not accepted. Main calls SHUTDOWN to wake the worker, then joins it before close. The worker does not use the firmware command API. No automatic retries, no downgrade to legacy close protocol. On fatal lifecycle failure the process exits; the kernel cleans up the instance, but cleanup may block. External timeout is not a guarantee against uninterruptible kernel waits.

Run after new artifact checksum verification and --abi/--probe/--connect regression:

    sudo /usr/bin/timeout --kill-after=2s 10s ./gcmd-reference --service
    echo "RC=$?"
    sudo journalctl -k -b --since '30 minutes ago' --no-pager
    /usr/sbin/lsmod | grep '^vchiq'
    ls -l /dev/vchiq

Expect CREATE_SERVICE GCMD with dynamic handle, CLOSED / CLOSE_DELIVERED, CLOSE_SERVICE, SHUTDOWN, completion thread joined, fd closed, RC=0; event ordering may interleave. No data or bulk operation. Stop if failure, timeout or new kernel anomaly; do not unload the shared driver. A04 is not a complete event/error-path test (A05).

## D03.A04 acceptance (2026-12-13)

- Run #4 https://github.com/SiliCAT/raspi-throttled/actions/runs/49132744972 completed successfully; source e8b23793975c6e3dcd0ec53fc70984eb52712966.
- Artifact 16684086310, ZIP SHA256 8a5fece6d75dff37185a889cc1c83274deef35d6d00ad8ba6459efa7804fcec9; independently downloaded and all seven manifest entries verified.
- Binary 792376 bytes; SHA256 8a1deb82b8a91567291a9f0b37cac83437184579b64fdb8f22e6132f35d79d00, identical to host checksum.
- Host --abi, --probe and --connect all RC=0. New layouts 32/48/32/32; ioctl numbers c030c402/c020c407/c40b/c411 match.
- Host --service: CREATE_SERVICE GCMD handle 0x00003001, CLOSED/CLOSE_DELIVERED, CLOSE_SERVICE, SHUTDOWN, worker join, fd close all PASS, RC=0. No firmware command was queued.
- Kernel journal no entries in 30-minute window; vchiq reference count 3 and root:root 0600 unchanged. This proves GCMD service availability and one normal lifecycle on this host, not query semantics or all failure paths.

## D03.A05 repeatability and safe negative paths

Use the exact accepted Run #4 binary (SHA256 above). No C, ABI, compiler, workflow or production changes in this phase. Run tests/a05-host-regression.sh as the regular administrator account, passing the absolute or relative binary path. The script verifies the accepted hash, refuses root invocation or a device already accessible to the caller, checks invalid CLI and denied open without sudo, then runs five sequential --service calls under sudo/timeout, checking all success markers and stopping at the first error. It compares driver/module and device metadata before/after, prints kernel journal from test start, and reruns --probe. Review kernel journal manually: no new VCHIQ errors/warnings, no unexpected changes. Do not run a retry after a failure or unload the shared driver.

A05 is a bounded host regression, not stress, concurrent-client testing or forced firmware failure. No automatic retry, no fault injection on production. The normal CLOSED event path and negative CLI/access paths are tested; injected AWAIT_COMPLETION/CLOSE_DELIVERED failures and uninterruptible waits remain unverified and must not be claimed as covered. A06 introduces the first fixed firmware query only after A05 acceptance.

## D03.A05 acceptance (2026-12-13)

- Host used accepted Run #4 binary SHA256 8a1deb82b8a91567291a9f0b37cac83437184579b64fdb8f22e6132f35d79d00.
- Initial regression script 65c4065 stopped at redundant sudo -v before privileged calls; 0f31c79 removed it and made actual sudo calls noninteractive. No sudoers changes.
- Revised script: invalid CLI RC=2, ordinary-user device open denied RC=1; all five sequential --service calls RC=0 with CLOSED/CLOSE_DELIVERED and thread join. Handles 0x00004001 through 0x00008001 in 0x1000 steps.
- Post-test --probe exact baseline, module count/reference list and device metadata unchanged, journal no entries in test window. Normal lifecycle and safe negative gates accepted, not proof of leak freedom or injected ioctl failure coverage.

## D03.A06 first fixed GCMD query

Sources: Linux v6.12 vchiq_ioctl.h, include/linux/raspberrypi/vchiq.h (element), vchiq_dev.c queue/dequeue and vchiq_arm.c VCHI message callback; legacy userland vchiq_lib.c vchi_msg_queue/vchi_msg_dequeue and vc_vchi_gencmd.c. New ABI: element 16, queue 16, dequeue 24 bytes; ioctl 0x4010c404 / 0xc018c408. Existing CREATE_SERVICE acquires a use reference; keep it through the single transaction and normal close rather than add use/release transitions. VCHI mode queues payload in kernel; main uses blocking DEQUEUE; completion worker may see MESSAGE_AVAILABLE or none if dequeue already pending. Keep modern close acknowledgement.

--query sends exactly 14 bytes (get_throttled plus NUL), once, then reads one response of at most 4088 bytes. Print entire raw response in hex, length, little-endian four-byte firmware status and escaped payload. Require status zero and expected throttled=0x prefix; this is a capture experiment, not strict parsing of the uint32 or its terminator (A07). No arbitrary command, no retry, no collector integration. On errors return nonzero after attempted normal teardown; outer timeout remains required and cannot guarantee interruption of every kernel wait. No assumption yet that GCMD sticky bits equal zero-input mailbox query, or are non-clearing. Do not induce undervoltage or other faults on production.

After verified new artifact download, rerun --abi, --probe, --connect and --service, each with RC=0. Then execute exactly one:

    sudo -n /usr/bin/timeout --kill-after=2s 10s ./gcmd-reference --query
    echo "RC=$?"

Capture raw hex, length, status, escaped response text and closure markers. Review kernel journal and module/device metadata. Stop on timeout, error, unexpected data or kernel anomaly. Do not repeat query until response evidence is reviewed. A07 will freeze response grammar and offline parser tests, D04 compares history semantics with the mailbox module.

## D03.A06 acceptance (2026-12-13)

- CI run 49137287990 success, commit c05711fa1f93e28d12189d515081df6314b0fc3a, artifact 16684904850. Independently verified ZIP SHA256 fda11ba13e6e6b5347e7cfbb46bd6df39af9c55864a4984e01f5bb87342a855e and all seven manifest entries.
- Binary 792672 bytes, SHA256 ea98b9be0676aa5b4f85ed2312fdf4f14062aad716d1c69fe9532ea7d29b5ae3 matches host. --abi, --probe, --connect and --service RC=0.
- Single --query RC=0, handle 0x0000a001, QUEUE and DEQUEUE PASS, length 18, raw 000000007468726f74746c65643d30783000, firmware status 0, text throttled=0x0 followed by NUL. All close/ack/shutdown/join/fd-close markers passed.
- Kernel journal no entries for 30 minutes; module references and root:root 0600 unchanged. No nonzero history bit observed, no assertion about destructive reads or semantic equivalence.

## D03.A07 strict response parser

Freeze a narrow admission grammar from the observed frame: four zero status bytes, ASCII throttled=0x, 1..8 ASCII hex digits, exactly one final NUL; no whitespace, extra bytes or embedded NUL. The 8-digit maximum is the uint32 domain, not a claim that all lengths have been observed on hardware. Preserve all 32 bits, including unknown bits. No value is committed on parse failure. Retain raw diagnostics; the normalized diagnostic line throttled_value=0x%08x appears only after successful query, close acknowledgement, shutdown, worker join and fd close. This is not yet the final collector CLI; consumers must check RC=0. No changes to ioctl ABI, worker, service lifecycle, command or static link setup.

make check runs the shared parser against 26 offline cases (observed zero, synthetic nonzero/current/history/unknown bits, max uint32, malformed status/prefix/length/hex/terminator, null pointers). Synthetic cases do not establish firmware bit semantics. CI never opens the device. The test executable is not shipped in the artifact. External timeout remains the required guard; internal deadline and transport-error injection remain A08-A09 work, not covered by A07. No production fault injection.

After new artifact verification, rerun --abi, --probe, --connect, --service. Then one --query under the same sudo -n /usr/bin/timeout --kill-after=2s 10s guard. Expect raw evidence and [PASS] GCMD response validated, normal teardown, then throttled_value=0x00000000 if the firmware again returns zero, RC=0. Check kernel journal and module/device metadata. Stop on failure. No cyclic collection or claim of historical bit equivalence.

## D03.A07 acceptance (2026-12-13)

- CI run 49138120156, commit 3a54afad274a532eced6718fea0549fcea03bd35, artifact 16686327459. CI logged all 26 parser cases PASS and seven manifest checks OK. Host binary SHA256 reported as 1f42d5af3bb2b2381b09770ff0f5af4fc74e99b48b1d9161a8918b7da5f33768.
- Host --abi, --probe, --connect, --service and --query RC=0. Handle 0x0000c001; raw 18-byte response unchanged, strict parser PASS; normal teardown followed by throttled_value=0x00000000.
- Journal no entries in 30-minute post-test window, module 118784 bytes / reference count 3 and root:root 0600 device unchanged. No real nonzero sticky-bit evidence.

## D03.A08 receive deadline and blocking audit

Linux v6.12 vchiq_dev.c: vchiq_ioc_dequeue_message returns -EWOULDBLOCK when blocking=0 and the message queue is empty; otherwise it copies one message and returns its length. Blocking dequeue waits interruptibly. CONNECT waits for shared transport, CREATE_SERVICE for ACK/NAK, QUEUE_MESSAGE uses QMFLAGS_IS_BLOCKING, CLOSE_SERVICE waits for service removal and close acknowledgement, SHUTDOWN removes services, AWAIT_COMPLETION waits for events, pthread_join waits for worker. vchiq_release uses wait_for_completion without interruptible suffix. Sources: vchiq_dev.c lines 135-286, 596-740, 1207-1313; vchiq_core.c lines 2473-2510, 2945-3100, 3217-3258. These paths do not guarantee a hard process deadline.

Only change receive policy: after the single successful QUEUE_MESSAGE, use blocking=0 and a 2000 ms CLOCK_MONOTONIC deadline with 10 ms sleeps (bounded by remaining budget). Only empty queue EAGAIN/EWOULDBLOCK may repeat dequeue. No retransmission; EINTR and other errors fail closed. A late response is rejected; then attempt existing normal teardown. Deadline bounds the polling loop, not an ioctl stalled in the kernel or later teardown. Retain external timeout 10s/kill-after=2s. No signals, thread cancellation, driver unload or production fault injection. The deadline values are experimental defaults, not measured firmware latency guarantees.

make check adds ten deterministic fake-clock/dequeue/sleep cases: immediate/delayed reply, empty queue deadline, late reply, EIO/EINTR/ENOTCONN, interrupted sleep, clock failure, and zero-length result passed to strict parser. They exercise the shared receive policy, not real ioctl failure injection. Existing 26 parser cases and ABI regression unchanged. Full lifecycle fault injection and process-level output gating remain separate work. Test executables not shipped.

Host: verify new artifact, rerun --abi/--probe/--connect/--service, then one --query with outer timeout. Expect [INFO] DEQUEUE_MESSAGE nonblocking deadline=2000 ms, valid raw response and normalized value after teardown, RC=0. MESSAGE_AVAILABLE may appear because receive no longer sets blocking dequeue_pending. Review journal and module/device state. Do not induce firmware failure on production or retry a failed transaction.

## D03.A08 acceptance (2026-12-13)

- CI run 49151230111 success, commit 30036c255ed8b3e1ec602445399df9e303b70159; 10 receive and 26 parser cases passed.
- Artifact 16691806149, independently recomputed ZIP SHA256 8ae0b90d3c2f597c2529cb49afc547d454a3dd6803b739c840510a5e20e31deb, seven manifest entries all match.
- Frozen binary 793072 bytes, SHA256 cfb79f316f5d310b9ac5e91708d7b542be354d7809cf0ca2c40a8ea294e5f821 matches host.
- Host --query handle 0x0000d001, nonblocking deadline 2000 ms, MESSAGE_AVAILABLE observed, response 18 bytes unchanged, strict validation and full teardown PASS, throttled_value=0x00000000, RC=0. Journal no entries for 30 minutes, module refs and device mode unchanged.
- Basic independent CLI/ABI/probe/connect/service host regression not supplied for this artifact; fold into A09 rather than request duplicate rounds. Real firmware timeout not induced.

## D03.A09 reference integration and bounded host regression

Freeze A08 production source and binary. Add test-only linker wrappers for open/ioctl/close/pthread_create/pthread_join; test-lifecycle builds the same gcmd-reference.c with a fake VCHIQ device and no real device access. Mock worker delivers MESSAGE_AVAILABLE and CLOSED and waits for close ack; this is a simplified model, not the actual kernel. Eighteen process-level cases include valid zero/nonzero and injected open/config/version/connect/create/thread creation/send/receive/timeout/parse/await/ack/close service/shutdown/thread join/fd close failures. Check actual process exit code and normalized output absence on failure. AWAIT/CLOSE_DELIVERED failures are modeled with an error returned by CLOSE_SERVICE, not a proof of recovery from a real stalled kernel. Existing 36 tests unchanged. Test binary not shipped. External timeout remains required. No source/ABI/flags change to the delivered binary.

Use the exact accepted A08 artifact for host regression (no new binary required):
    bash tests/a09-host-regression.sh ./gcmd-reference

Run as ordinary administrator; script checks frozen SHA256, uses sudo -n only for actual commands, validates safe negative paths, runs basic CLI/ABI/probe/connect/service and three sequential --query calls spaced one second apart, verifies lifecycle markers and normalized output, records optional GNU time statistics (or bash time if unavailable), then checks probe, module/device metadata and journal. Timing includes sudo/timeout wrappers; RSS, if present, is wrapper-level max RSS, not isolated program memory. No new packages required. Stop on first failure; no automatic retry, no production fault injection, no stress or concurrent queries. Three queries approved for finite regression only; nonzero history behavior and destructive-read semantics still unverified. Journal requires human review. A09 acceptance freezes the reference before D03.B.

## D03.A09 acceptance and A-series reference freeze (2026-12-13)

- Initial CI 49151820638 (791ab2a) compiled all binaries, then failed after 12 lifecycle cases: simulated AWAIT_COMPLETION EIO woke CLOSE_SERVICE and the main thread could _Exit before the worker logged its perror. Test-only fix 206b03b records the injected AWAIT_COMPLETION/CLOSE_DELIVERED fault before waking the main thread and requires the fault marker, fatal CLOSE_SERVICE diagnostic, RC=1 and no normalized value. No production source change or removed cases.
- Final CI https://github.com/SiliCAT/raspi-throttled/actions/runs/49152974340 at 206b03b749010abf05071cb1448618ee69a27cd3: 18 lifecycle/output + 10 receive + 26 parser = 54/54 PASS; ABI/CLI, static ELF and manifest checks passed.
- Artifact 16692900801, ZIP 366465 bytes; independently recomputed SHA256 ed4028d3fa829289d822017cd650e7efbe993d0f1593c0c778a16c4b57a32cf8 and all seven manifest entries match.
- Final binary 793072 bytes, SHA256 cfb79f316f5d310b9ac5e91708d7b542be354d7809cf0ca2c40a8ea294e5f821, identical to the previously accepted A08 host binary. Frozen implementation source commit 30036c255ed8b3e1ec602445399df9e303b70159; frozen test-suite commit 206b03b749010abf05071cb1448618ee69a27cd3. Preserve this reference when exploring D03.B.
- Host A09 script from 791ab2ae9dcc553d9071d054e132c836be7d9729: SHA256 match; ABI/help, invalid CLI RC=2, unprivileged query denied RC=1 with no normalized value, probe/connect/service RC=0. All three sequential queries RC=0, MESSAGE_AVAILABLE, QUEUE/DEQUEUE, strict parser, CLOSED/CLOSE_DELIVERED, shutdown and join passed. Handles 0x0000f001, 0x00010001, 0x00011001. Each response 18 bytes, raw 000000007468726f74746c65643d30783000, normalized 0x00000000. Post-test probe exact baseline, vchiq references unchanged (3), device root:root 0600 unchanged, journal no entries.
- Wrapper-level wall/user/system milliseconds: 172/24/42, 169/23/44, 170/29/39; means 170.33/25.33/41.67, CPU sum mean 67 ms. Bash time fallback; no peak RSS data. Includes sudo and timeout, not isolated query process measurements.
- A01-A09 acceptance is scoped to observed normal host runs, safe negative access/CLI paths and offline simulated failures. It does not establish actual firmware failure recovery, hard kernel deadline, leak freedom, nonzero sticky-bit semantics, or cross-kernel execution. D03.B/D04/D05/D06 remain open. No production replacement authorized.

## D03.B01-B02 single-thread design

See [d03-b-design.md](d03-b-design.md) for the source audit and proposed compatibility lifecycle. The frozen A-series implementation remains unchanged.

## D03.B03 implementation (2026-12-13)

Add independent gcmd-minimal.c using the unchanged A-series native ABI header. No firmware command, no pthread create/join, no CLOSE_DELIVERED, no version fallback. A-series source and 54-case suite remain unchanged. New target uses same native ARM64 static glibc build, excluding -pthread; CI runs the old check target and separate check-minimal (ABI, help, invalid and unsupported query RC=2) and publishes a separate vchiq-minimal-arm64 artifact with checksum/ELF records. No real device in CI. B06 process-level error tests are not yet implemented.

B03 --probe admits the reviewed 4088-byte payload capacity and driver version >=7 with min <=6; --connect declares version 6 once on a fresh fd; --service opens GCMD (version/min=1, is_vchi=1), closes, shuts down, then drains count=1 events using 4096-byte fallback buffer. Accept optional OPENED before exactly one CLOSED, then AWAIT=0; reject message/bulk/unknown/duplicate events, invalid cookie/header, more than 8 events or missing CLOSED. Failure skips unsafe drain if close/shutdown failed, attempts fd close, returns nonzero. External timeout remains required; kernel release may block. This is service-only, not a query or complete production client.

B04 host: download and verify separate minimal artifact, chmod u+x gcmd-minimal (ZIP may lose mode), run --abi/--help without sudo, --probe/--connect/--service under sudo -n /usr/bin/timeout --kill-after=2s 10s. Run only one initial --service, inspect CLOSED consumption and AWAIT=0, RC=0, kernel journal and module/device metadata before further repeats. Stop on error or timeout; no driver unload, no automatic retry. No real get_throttled until B05. A-series frozen binary remains the reference.

## D03.B03-B04 acceptance (2026-12-13)

- First B03 CI 49156812479 compiled both programs and passed all A tests; B CLI recipe incorrectly used single dollar signs. Test-only fix c144f04 doubled them. CI 49158535799 successful.
- Independent ZIP/manifest verification: A artifact 16695230871 SHA256 def8cbd833831b37ed718ef57fa4acb0416c5d449e7ac9491d263cc2186fcc76, B artifact 16695002001 SHA256 6d7d5c602a56efabb52cbe1610eaec219f64547160e843894bc874f838f7b2ca; 7/7 entries each. A binary remains 793072 bytes and frozen SHA256 cfb79f316f5d310b9ac5e91708d7b542be354d7809cf0ca2c40a8ea294e5f821.
- B binary 709928 bytes SHA256 3c444c78ecf5d32f76f6c05e7f668affdff20fadb0552f5bbd16e11cae5e1d17 matches host. Native static unstripped ELF. B04 ABI/probe/connect/service RC=0. Host GCMD handle 0x00012001, CLOSE_SERVICE without CLOSE_DELIVERED, SHUTDOWN, one CLOSED consumed, AWAIT=0 and close PASS. Module/device unchanged, journal no entries. This is one initial service-only lifecycle; repeated runs deferred to B05/B06. Size difference 83144 bytes, not yet a like-for-like functional comparison.

## D03.B05 fixed firmware query

Port the A08 transport adapter/query routine verbatim into gcmd-minimal.c; use the unchanged shared gcmd-response.h and gcmd-receive.h. One get_throttled request of 14 bytes, 4088-byte receive buffer, 2000 ms monotonic receive deadline with 10 ms empty-queue polling. No retransmission. Keep B04 client-6 single-thread lifecycle. Query mode permits at most one MESSAGE_AVAILABLE before CLOSED; service-only still rejects it. Do not require the optional notification. Drain after successful CLOSE_SERVICE and SHUTDOWN even on query failure; publish throttled_value only after successful query, drain and fd close. No pthread, no explicit CLOSE_DELIVERED, no kernel ABI change. A reference, shared headers, existing 54 tests and workflow unchanged. B ABI report adds existing queue/dequeue declarations; CLI check rejects --query extra instead of bare --query (CI never accesses device). B-specific process-level fault injection remains B06.

Host: verify new B artifact, keep frozen A and previous B03 binary separately if available. Rerun --abi, --probe, --connect and --service; then one --query under sudo -n /usr/bin/timeout --kill-after=2s 10s. Expect strict response evidence, CLOSE_SERVICE, SHUTDOWN, optional MESSAGE_AVAILABLE consumed during drain, exactly one CLOSED, AWAIT=0, single-thread query lifecycle and close, normalized value and RC=0. Check journal and module/device metadata. Stop on first failure; no hardware fault injection, no cyclic collection. Nonzero sticky semantics and cross-kernel compatibility remain open.

## D03.B05 acceptance (2026-12-13)

- CI 49159384163 at c93e693006b92770fbd3424110dba01e65667428 succeeded. A artifact 16695325897 ZIP SHA256 5632a62d3da97a0c80c0cfdc6734a78f3ad989b99ce80e9b77e90bf577c33857; B artifact 16695300968 ZIP SHA256 2253336d16c93990aa496c73d91f0d98b200d0c33df1b91f952e27de15814227. Independently verified both ZIP hashes and 14 manifest entries. A unchanged at 793072 bytes and frozen SHA256. B 710704 bytes SHA256 cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec matches host.
- Host ABI/probe/connect/service RC=0, handle 0x00013001, CLOSED=1/messages=0. Query handle 0x00014001, fixed request and nonblocking receive, same 18-byte zero frame, strict validation, successful CLOSE/SHUTDOWN, MESSAGE_AVAILABLE then CLOSED, completion_events=2 opened=0 closed=1 messages=1, AWAIT=0, fd close, normalized zero, RC=0. Kernel journal empty, module and permissions unchanged.
- B05 is 82368 bytes smaller than A09 (10.39%), same compiler/static/unstripped build. No isolated memory or CPU comparison yet. This is a successful normal transaction, not proof of all failure paths or sticky-bit equivalence.

## D03.B06 independent single-thread regression

Freeze B05 source and binary. Add separate linker-wrapped fake device (no pthread, no real device) and 30 process-level tests. Enforce order and valid arguments, client version 6, one command, no CLOSE_DELIVERED, drain only after shutdown. Tests cover normal zero/nonzero, optional notifications, service-only, injected open/config/version/connect/create/send/receive/timeout/parse/close/shutdown/await/fd-close failures and malformed, missing, duplicate or out-of-order completions. Verify exit status, final value on success, absence of value on failure; query errors must still drain and close in the mock. Real kernel failure or resource release cannot be proven by this model. A's 54 cases and shared helpers unchanged; check-minimal adds B tests. Test executable excluded from artifact. No hardware fault injection.

Use frozen B05 binary with tests/b06-host-regression.sh. The script repeats safe negative CLI/access and three sequential queries, checks all lifecycle markers and exactly one value, verifies post-test state. It records wrapper-level timing (GNU time if available, otherwise Bash time), not isolated process RSS/CPU. No retry; stop on anomaly. B07 can use these preliminary measurements but a fair timed A/B comparison needs same-session measurements. No new production source or dependency.

## D03.B06 acceptance and B-series freeze (2026-12-13)

- CI 49160020783 at 66a024cf5b68ba86d5cd052c261d86836c78d7d8: 26 parser + 10 receive + 18 A lifecycle + 30 B lifecycle = 84/84 PASS. Both artifacts independently checked: B 16695721297 ZIP SHA256 936311973e36666b2772b621c124f2b1a631cc423f0223ed9453b450e7d1ba90; A 16694899780 ZIP SHA256 c69ceebd9c928273274693fee2bd804645908d2d4deedb3d30ef469f0bc2fab2; all 14 manifest entries match.
- Frozen B implementation c93e693006b92770fbd3424110dba01e65667428; test-suite commit 66a024cf5b68ba86d5cd052c261d86836c78d7d8. B binary 710704 bytes SHA256 cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec. A binary 793072 bytes SHA256 cfb79f316f5d310b9ac5e91708d7b542be354d7809cf0ca2c40a8ea294e5f821 unchanged.
- Host B06 SHA/ABI/help, invalid CLI RC=2, denied unprivileged query RC=1/no value, probe/connect/service RC=0. Three complete queries RC=0, handles 0x00016001, 0x00017001, 0x00018001; each raw 000000007468726f74746c65643d30783000, normalized zero, two events (message=1, closed=1), AWAIT=0 and fd-close. Post-test probe, module ref count 3, root:root 0600 device unchanged, no journal entries.
- Wrapper wall/user/sys milliseconds: 173/18/50, 172/25/41, 168/20/44; averages 171/21/45, total CPU 66 ms. A09 earlier averages 170.33 wall/67 CPU. Distinct sessions, no isolated program metrics or peak RSS. B 82368 bytes smaller (10.39%). Freeze both executable sources and tests.
- Scope: observed normal firmware zero values, safe negative access/CLI, offline simulated failures. Not proof of leak freedom, hard kernel deadline, firmware nonzero/sticky semantics or cross-kernel ABI compatibility.

## D03.B07 paired A/B measurements

Use the exact frozen executables with tests/b07-ab-comparison.sh ./gcmd-reference ./gcmd-minimal. No new packages or recompilation. Four pairs AB, BA, BA, AB, total eight sequential queries spaced one second apart. All samples validate lifecycle and normalized value; stop on first failure, no retry/concurrency/stress. Record raw values rather than force equality; sequential differences may reflect real state changes. Bash time always measures sudo/timeout wrapper. If /usr/bin/time already exists, insert it inside sudo/timeout to measure the target command's wall/CPU/max RSS (GNU time resolution and exec overhead apply). Otherwise report program metrics unavailable; do not install anything. Record pre/post load and module/device metadata, post-test probes and journal. Small sample intended for gross practical comparison, not a statistically powered claim. A/B same-function measurements precede B08 selection; D04/D06 remain open.

## D03.B07 paired comparison acceptance (2026-12-13)

Frozen A and B hashes/sizes matched. Target 6.12.121+deb13-arm64; four counterbalanced pairs AB/BA/BA/AB, eight RC=0, identical raw zero responses and normalized values in every pair. All lifecycle checks passed. Handles 0x00019001 through 0x00020001 in execution order. Both post-test GET_CONFIG probes succeeded, module references and device metadata unchanged, journal no entries. Loadavg before/after 0.02 0.14 0.16. No GNU time; program-specific timings/RSS unavailable.

| Pair | Order | A wall/user/sys ms | B wall/user/sys ms |
|---|---|---|---|
| 1 | AB | 209/12/61 | 172/13/54 |
| 2 | BA | 170/22/44 | 453/13/59 |
| 3 | BA | 170/22/45 | 172/7/61 |
| 4 | AB | 168/23/42 | 171/8/58 |

All samples retained. Mean wall A 179.25 ms, B 242 ms; median wall A 170 ms, B 172 ms. Mean total CPU A 67.75 ms, B 68.25 ms; median CPU A 66.5 ms, B 67.5 ms. B's 453 ms sample is real; only 72 ms CPU, versus 66-68 ms on the other B samples. No per-stage timing, so source of delay unknown; possible waiting/scheduling/wrapper delay, not evidence of a particular cause. Four pairs do not establish statistical equivalence or tail-latency superiority. Both typical wrapper costs are small for a low-frequency collector. No production stress or extra packages for RSS.

## D03.B08 conditional technical selection

Choose B (frozen gcmd-minimal from c93e693) as the candidate for D04/D05/D06, not a production release. Advantages: one userspace thread, no cross-thread close acknowledgement coordination, 82368 bytes (10.39%) smaller at same compiler/static unstripped build, same strict parser and receive policy, 30 independent lifecycle cases plus 36 shared tests, observed normal query and close success. A (frozen gcmd-reference from 30036c2) remains the modern client-8 reference and research alternative, not an automatic retry/fallback. B depends on retained legacy client-6 semantics; upstream v6.12/v6.19 source evidence and current host runs are positive but not a future ABI promise. No speed/RSS advantage claimed. Revisit selection if D04/D06 expose semantic or compatibility failure. Both sources, build inputs and tests stay frozen; no production collector switch. D03 research scope complete.

## D04.01 target preflight

Original kernel module remains the semantic reference (RPI_FIRMWARE_GET_THROTTLED, input value zero; no clear requested, strict tag/response checks). A/B above compares two userspace clients, not the mailbox property route. Current host runs 6.12.121+deb13-arm64; existing kernel module workflow is pinned to 6.12.107+deb13-arm64 / 6.12.107-1 / older snapshot and old target CRC evidence. Do not load the old binary or reuse old CRCs as current evidence. First obtain current installed image version, firmware version, module/sysfs presence and target Module.symvers evidence if headers already exist; do not install headers or compile on production. If matching module missing, design isolated CI build with current exact image/header/common/kbuild packages, verified snapshot, full vermagic and all symbol CRCs checked against that target; retain main and original module source. Only after independent artifact acceptance consider temporary load, no persistent deployment or collector switch. D04 compare sequential mailbox/GCMD observations in balanced order; preserve raw full 32-bit values and RC, do not clear history or deliberately induce undervoltage/overheat on production. All-zero matching cannot prove nonzero/sticky semantics; capture naturally occurring nonzero evidence or plan safe independent lab validation. D06 same binary across kernels still required.

## D04.01 host acceptance and D04.02 isolated reference build (2026-12-13)

Target uname 6.12.121+deb13-arm64, Debian image/header 6.12.121-1, arm64; raspi-firmware 1.20240424+ds-6; running firmware timestamp 2025-04-30T13:33:39. Original module not found and sysfs absent. Installed headers supply the following verified host evidence:

| Symbol | Old 6.12.107 CRC | Current 6.12.121 CRC |
|---|---|---|
| rpi_firmware_property | 0x50c2ae54 | 0x50c2ae54 |
| rpi_firmware_property_list | 0x2cc495c5 | 0x2cc495c5 |
| rpi_firmware_put | 0x063e9296 | 0x063e9296 |
| rpi_firmware_find_node | 0x1378139c | 0x8ed0c7e3 |
| rpi_firmware_get | 0x380c8361 | 0x26a5b392 |

All five vmlinux EXPORT_SYMBOL_GPL. Two changed CRCs are directly referenced by the original module; exact ABI rebuild needed. User-space normal queries already validated on this kernel; same-binary runtime test across distinct kernel releases still open (D06).

D04.02 adds independent .github/workflows/build-d04-module.yml on test/vchiq-userspace only, derived from original verified module workflow. Keep original root source, Makefile, main and D03 workflow untouched. Pin KVER=6.12.121+deb13-arm64, KABI=6.12.121+deb13, KPKGVER=6.12.121-1, same image digest and snapshot 20261212T000000Z as D03. Exact image/header/common/kbuild package availability in that snapshot remains a CI admission gate; generic linux-libc-dev success does not establish it. Check all four exact packages, compiler, target header release, five host CRCs, native ELF REL, full image-module vermagic, and all imported modversion CRCs against target Module.symvers. Publish seven files plus manifest, no installer or deploy scripts, no module load in CI. Temporary reference only; no permanent install, no collector changes. D04.03 host module admission/load and D04.04 balanced semantic comparisons only after D04.02 artifact review. Natural nonzero evidence required for sticky semantics, no deliberate production fault generation.

## D04.02 build acceptance (2026-12-13)

Run 49162989320 at b183c59c573b7b4b269960dc63d012048a1e33df success. All four exact packages 6.12.121-1 resolved from Debian Security snapshot 20261212T000000Z, five target firmware CRCs matched, full vermagic 6.12.121+deb13-arm64 SMP mod_unload modversions aarch64, 16 imported CRCs verified. Artifact 16696299601 ZIP 107796 bytes SHA256 36d3f0e73570a1be14d265ab25287ac206b501dc2c15419b42c39bac90df2c27; independent ZIP and all seven manifest checks passed. Module 321752 bytes SHA256 8d4c4abc29ae68ef7efb5390d3def40fb11f7bced041b15ed326376f307e5cd0. Concurrent userspace CI 49162989313 passed 84 tests; both independent artifact manifests and frozen A/B binaries verified unchanged. No module loaded in CI.

## D04.03/04/06 temporary comparison session

Use tests/d04-mailbox-comparison.sh with the exact module and B executable. No installation, no persistent config, no forced module load/unload, no new software. Run only if no other admin is manipulating the reference module and no collector is actively using the temporary sysfs path; do not change production configuration merely for this test. Admission verifies both hashes, running kernel, installed image/header versions, full vermagic and all 16 actual imported CRCs against host headers. One temporary insmod, read-only sysfs mode 0444, four balanced M/B pairs (MB/BM/BM/MB, eight sequential reads with one-second spacing), output full values and each RC, no retries. Cleanup trap attempts ordinary rmmod, checks sysfs/module disappearance and VCHIQ state; manual journal review required. Out-of-tree/unsigned-module taint may persist after unloading, so this is not a guarantee of restoring all kernel state; record taint before/after. External timeout does not guarantee recovery from uninterruptible kernel waits. Differences are evidence to investigate rather than automatic failure; matching zeros do not close D04.05 sticky/nonzero semantics. No fault induction. Script is new and awaits host execution.

## D04.03/04/06 host acceptance (2026-12-13)

- Session script 686ce96e8042507ac00139c6e4749909884dc469; exact module SHA256 8d4c4abc29ae68ef7efb5390d3def40fb11f7bced041b15ed326376f307e5cd0 and B05 SHA256 cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec. Running kernel 6.12.121+deb13-arm64, 16/16 imported CRCs independently matched installed headers, insmod successful, module size shown by lsmod 12288, sysfs 0444.
- Four pairs MB/BM/BM/MB: all eight reads RC=0 and 0x00000000; four pair matches. B handles 0x00021001 through 0x00024001, each raw frame 000000007468726f74746c65643d30783000, validated status 0, message=1 and closed=1, successful close/shutdown/drain. Zero-state agreement only.
- Normal rmmod, module and sysfs absent; VCHIQ references 3 and device 0600 root:root a:104 unchanged. Taint before/after 13313 (0x3401, bits 0,10,12,13), no additional bits observed; kernel journal no entries, D04_RC=0. No permanent deployment.
- D04.05 firmware nonzero semantics not yet verified. D04.07 partial findings archived, not full semantic acceptance.

## D04.05 sticky-bit evidence and deferred nonzero gate

Raspberry Pi official get_throttled documentation https://www.raspberrypi.com/documentation/computers/os.html#get_throttled defines bits 0..3 as live conditions and 16..19 as past conditions. A Raspberry Pi engineer's 2019 explanation https://forums.raspberrypi.com/viewtopic.php?t=241736 distinguishes persistent-for-firmware-session and recent sticky banks: argument-free GCMD returns the former, while nonzero arguments select recent history and low mask bits can clear it. Do not infer survival across reboot/power cycle. This is historical engineer documentation, not direct inspection of running firmware implementation. Mainline GET_THROTTLED property introduction (https://git.zx2c4.com/linux-rng/log/include/soc?id=4b78317679c4f3782a3cff0ddb269c1fcfde7621&showmsg=1) documents low live/high history halves; upstream v6.12 hwmon (https://github.com/torvalds/linux/blob/v6.12/drivers/hwmon/raspberrypi-hwmon.c) sends 0xffff. Original module explicitly sends zero, B sends argument-free get_throttled including NUL. Both request paths avoid explicit reset; no public firmware implementation evidence establishing identical history bank selection in this exact 2025-04-30 firmware. All-zero comparison cannot discriminate the two banks or prove absence of clearing side effects.

Do not force undervoltage, overheat, reboot, or deliberately clear flags on production. Keep D04.05 pending natural nonzero evidence or independent lab. When historical bits naturally become nonzero, record full raw value and current/history masks, verify matching firmware/kernel identity and repeat the same admitted temporary comparison in both orders. Observe whether historical bits persist across reads, distinguish transient live changes, and note any competing readers or resets. A matching nonzero sample supports the observed bits only, not all possible flag combinations or reboot behavior. Existing offline nonzero parser tests prove bit preservation, not firmware semantics. Do not substitute zeros on failure. Do not block independent D05 candidate packaging design on absence of a naturally occurring fault; actual production switching requires explicit acceptance of remaining semantic risk and D06 results. No new source changes in this archive.
