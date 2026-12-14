# D05.03 — deployment and collector boundary

Status: standalone product validated; installed binary SHA and initial collector-to-node_exporter integration accepted on Raspi4, 2026-12-14. See README.md for scope and outstanding observations.

## D05.03a — standalone installation

The deliverable is a single static executable, no daemon, no kernel module, no headers, no package installation, no boot config. Proposed fixed path: /usr/local/bin/raspi-throttled-query, root:root 0755. Do not set setuid or change /dev/vchiq permissions. Normal querying requires the existing device access policy (0600 root:root on Raspi4). Use an already privileged host collector if that is its actual configuration. Do not grant blanket sudo or device access to containers.

Verify source provenance and frozen binary SHA256 before installing. Preserve the exact accepted executable locally beyond Actions Artifact expiry. Check destination first: if absent, use install -o root -g root -m 0755; if already present and identical and correctly owned, retain it; if different, symlink, or ownership is unexpected, stop for explicit administrator decision. Do not silently overwrite another binary. Verify installed SHA256 and metadata, then run one standalone query with external timeout and verify RC=0, exact 11-byte stdout, empty stderr. No collector change in this gate. Uninstall/rollback only the explicitly installed and identified file, after confirming no consumers still depend on it; no changes to old kernel module or any service. A dedicated installer is not needed for one file at this stage.

## D05.03b — collector integration

Review current local collector and service/timer before any change. Determine actual path, user, scheduling interval, existing metric names/labels, output file and atomic write behavior, failure behavior and systemd sandbox/device visibility. Preserve existing decode and dashboard contract, with only the acquisition source replaced where possible. Invoke /usr/local/bin/raspi-throttled-query without arguments under an external timeout. Validate status AND exact output format before decoding. Nonzero bitmaps are valid data; failed query must not synthesize zero, preserve stale success without indicating failure, or silently fallback to another backend. Retain separate stderr diagnostics; decide invalidation/health metric policy from actual existing source rather than guessing. No new daemon, timer or Prometheus configuration unless required by audited collector. No permission broadening or production switch in this proposal.

## D05.04 and later

Test standalone deployment, collector success and safe failure using offline/mock inputs first, then an explicitly approved host cutover and post-test metric/journal verification if semantic risk is accepted. No production fault induction. D04.05 requires natural nonzero comparison evidence; D06 requires same SHA on a distinct kernel. Do not imply these passed or require a special production reboot.

## Implemented integration and evidence

Collector change: SiliCAT/rpi-metrics commit 8936bb23550b1650de3ef6ba51d3494264fe6686. Independent binary /usr/local/bin/raspi-throttled-query SHA verified against frozen product. Component installer succeeded without starting timer; manual oneshot published ten metrics including read_success=1; timer start showed 15-second planned interval; local node_exporter exposed ten samples; persistent enable symlink created. Central scrape, dashboard, repeat installation, new-collector removal, actual reboot, long-running observation and nonzero semantics not established by this initial log. No extra services or device permission changes are required by the new collector source. Retain standalone product when removing collector. D04.05 and D06 remain open.
