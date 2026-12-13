# raspi-throttled-query — D05 用户态产品候选

Status: D05.01 CLI and D05.02 initial standalone build candidate; CI accepted; initial host acceptance pending. Not a production release. Derived from frozen B05 c93e693006b92770fbd3424110dba01e65667428; phase-one main 1cd6d721a044bd06c7430f47b53b6ed3ddc73093. A/B sources, tests, original kernel module and deployment tools remain unchanged.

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

Use tests/d05-host-regression.sh with the exact product and frozen B05. Verify artifact first. Three product/reference pairs PB/BP/PB, one-second spacing, no retries. Product successful stdout must equal exactly 11 bytes (0x + eight lowercase hex digits + LF), stderr empty; validate invalid args and denied unprivileged access. Preserve sequential values even if different, inspect journal manually. No installation, collector changes, module load or deliberate nonzero state. Host verification pending, D05.03/D05.04 and D06 remain separate.
