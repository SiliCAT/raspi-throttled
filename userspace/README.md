# raspi-throttled-query — D05 用户态产品候选

Status: D05.01 CLI and D05.02 initial standalone build candidate; CI, standalone host acceptance and initial collector integration passed; product executable frozen and in use on Raspi4. No formal GitHub Release yet. Derived from frozen B05 c93e693006b92770fbd3424110dba01e65667428; phase-one main 1cd6d721a044bd06c7430f47b53b6ed3ddc73093. A/B sources, tests, original kernel module and deployment tools remain unchanged.

## CLI contract

| Invocation | stdout | stderr | exit |
|---|---|---|---|
| raspi-throttled-query | one lowercase 0x + 8 hex digits + LF | empty on success | 0 |
| query/transport/teardown failure | no value before success | diagnostic | 1 |
| stdout I/O failure | may be incomplete; caller must reject | diagnostic when possible | nonzero |
| --help | usage line | empty | 0 |
| any other arguments | empty | usage | 2 |

No general firmware command, no arguments selecting device or clearing flags, no automatic fallback/retry, no background daemon, no setuid, no permission changes. Fixed /dev/vchiq, fresh client version 6, one get_throttled request, original 2000 ms monotonic receive policy, strict parser, explicit CLOSE/SHUTDOWN/drain/close before publishing value. Preserve all 32 bits, including unknown bits. Full executable deadline is not guaranteed by polling; use external timeout; uninterruptible kernel waits remain possible. --help and invalid args do not open the device.

The product-only source removes experimental modes, INFO/PASS/hex dumps and changes final output to the same raw value format as the original sysfs endpoint. Reuses frozen native ABI, parser and receive headers directly; no new kernel API, no new lifecycle design. B05 frozen diagnostic executable remains useful for research. Original kernel module remains independent.

## Build and acceptance

Native arm64 Debian trixie, pinned image and snapshot 20261212T000000Z, GCC 14, static glibc, no target kernel headers, no Raspberry Pi userland library. D05 workflow builds and runs all 84 frozen A/B tests, verifies both frozen binary hashes, then builds product and runs 32 additional cases (28 query paths, help, two invalid argument cases, /dev/full output failure). The test adapter reuses B06 mock and moves only its test-only completion marker to stderr. No hardware access in CI. Product is unstripped for consistent comparison. Separate Artifact, seven manifest entries, no installer, no automatic Release.

First host acceptance: verify trusted artifact and SHA256SUMS in separate directory, chmod u+x if ZIP lost mode, file; --help and invalid CLI without sudo; unprivileged query must fail on current 0600 device with empty stdout; root query via sudo -n /usr/bin/timeout --kill-after=2s 10s ./raspi-throttled-query; capture stdout/stderr separately and require RC=0 and exact format, empty stderr. Repeat sequentially, compare with frozen B05 on same session, inspect module/device state and kernel journal. Nonzero readings valid, never treat error as zero. No package install, no kernel changes, no collector switching. Future D05.03 collector interface/deployment and D05.04 integrated acceptance are separate gates. D04.05 natural nonzero sticky semantics deferred; D06 same product binary across different kernel releases remains open; do not induce faults or reboot production just for test.

Collector design: use the product as a fixed root-owned query source, preserve existing textfile bit decoding and labels, check RC and exact one-line format before using output, reject timeout/permission/format/teardown failure, no silent zero or stale success. Actual collector policy must be reviewed from its real source before implementation. No changes to production in this commit.

## D05.02 CI acceptance (2026-12-13)

Run 49170191607, source 226e59addee51c604c504cc3012b1751a44d7c68, 84 frozen A/B cases plus 32 product cases = 116/116 PASS. A/B SHA256 checks matched exactly. Artifact 16699716186 ZIP 332058 bytes SHA256 475361e684b6e0df06ddbf5bdbd1cf6ace1f978c4ca64acb010f10d1f18ef875; independent ZIP/7-entry manifest verification passed. Product 710544 bytes SHA256 f4982f95d44f24e80345cc62ebbf61cd461e71b7c685e4757bd8f112ccddc2db, ELF64 LE AArch64 static, unstripped, BuildID 118716a6147bc070d5ce0024ce783ecbb9bd136f, no INTERP or dynamic section. 160 bytes smaller than B05; no size optimization/toolchain change planned.

Use tests/d05-host-regression.sh with the exact product and frozen B05. Verify artifact first. Three product/reference pairs PB/BP/PB, one-second spacing, no retries. Product successful stdout must equal exactly 11 bytes (0x + eight lowercase hex digits + LF), stderr empty; validate invalid args and denied unprivileged access. Preserve sequential values even if different, inspect journal manually. No installation, collector changes, module load or deliberate nonzero state. Host verification completed below; D05.03/D05.04 and D06 remain separate.

## D05.02 host acceptance and product freeze (2026-12-13)

Host verified exact product SHA256 f4982f95d44f24e80345cc62ebbf61cd461e71b7c685e4757bd8f112ccddc2db, 710544 bytes, file reports ELF64 LSB aarch64 static unstripped, GNU/Linux 3.7.0 note (not a demonstrated minimum runtime kernel), BuildID 118716a6147bc070d5ce0024ce783ecbb9bd136f. B05 reference 710704 bytes, frozen SHA unchanged. Running 6.12.121+deb13-arm64. Script ceba03f4acb9f196c70fe2814e26fb5f610e21de passed help RC=0, invalid --query/--invalid RC=2 empty stdout, unprivileged EACCES RC=1 empty stdout. Three PB/BP/PB pairs, all six reads RC=0 and 0x00000000; P exactly 11 bytes and empty stderr each time. B handles 0x00026001, 0x00027001, 0x0002a001, raw frame 000000007468726f74746c65643d30783000, successful close/shutdown/drain. Post-probe passed, module refs 3, 0600 root:root a:104, taint 13313 and mailbox reference absent unchanged, no kernel journal entries. Normal-zero equivalence only.

Second CI 49173493183 at ceba03f4acb9f196c70fe2814e26fb5f610e21de passed 116/116 and A/B SHA gates. Artifact 16700777970 ZIP 332658 bytes SHA256 89c70e4d47465374aa0a10c3619dd30cd7a27cb239bbe400de4e3b34706f7ed0, independently checked ZIP and all seven manifest entries. Product exact same 710544-byte SHA as first artifact and host. Freeze product source 226e59addee51c604c504cc3012b1751a44d7c68, both A/B references and shared headers. D06 must test the identical product binary; retain trusted artifact locally because Actions retention is 30 days. No automatic rebuild on kernel upgrade.

## D05.03 deployment and collector boundary

See [deployment.md](deployment.md). D05.03a independent binary installation and D05.03b collector integration implemented on Raspi4; D05.04 initial host-to-node_exporter acceptance passed below. D04.05 deferred to naturally occurring nonzero evidence; D06 deferred to next planned kernel change or separate lab. Neither is declared passed.

## D05.03–D05.04 initial integrated host acceptance (2026-12-14)

Collector maintained separately in [SiliCAT/rpi-metrics](https://github.com/SiliCAT/rpi-metrics/commit/8936bb23550b1650de3ef6ba51d3494264fe6686), base 662360a2703194bd795735683a6c84ea25eecb9d. Only collector, component installer and two READMEs changed. Default no-argument source now /usr/local/bin/raspi-throttled-query, with timeout -k 1s 4s; explicit two-argument file input retained. Existing status/hex validation, atomic textfile replacement, eight condition samples, raw value and read_success semantics unchanged. On failure publish only read_success=0; no implicit zero or sysfs fallback. Bash command substitution strips trailing newlines; byte-exact output was validated separately in D05.02. Service, timer (15s), uninstall and top-level deploy remain unchanged. Installer checks executable presence but does not install the product.

User report from Raspi4: installed product SHA256 f4982f95d44f24e80345cc62ebbf61cd461e71b7c685e4757bd8f112ccddc2db matched frozen version. Local collector and install.sh matched the intended revised source. At 11:49 EST, sudo bash install.sh succeeded; timer was loaded, disabled, inactive. Manual oneshot completed successfully; service journal showed normal start/deactivation/finish. Textfile /var/lib/node_exporter/textfile/raspi_throttled.prom contained read_success=1, raw=0 and all eight current/historical samples=0. Timer started successfully, LAST 11:50:15 and NEXT 11:50:30 EST; node_exporter http://127.0.0.1:9100/metrics returned all ten expected samples with same values. systemctl enable created timers.target.wants symlink. Initial installation, single collection, scheduled activation, local exporter publication and enable configuration accepted. No product source changes or rebuild required for deployment.

Scope: this establishes initial integrated operation on current host, not sustained reliability, actual reboot persistence, second installation/upgrade/uninstall on the new collector, live nonzero/failed firmware behavior, central Prometheus scrape or Grafana rendering. D05 active initial host delivery accepted; remaining observations can occur during ordinary operation. D04.05 and D06 remain explicitly open; no deliberate fault or special production reboot. Preserve exact deployed SHA locally; later CI artifacts are not automatically accepted as replacements. No formal Release or branch merge performed by this archive.
