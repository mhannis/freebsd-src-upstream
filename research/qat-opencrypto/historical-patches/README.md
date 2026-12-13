# FreeBSD 1600028 QAT patch series

These patches start from upstream FreeBSD commit
`1485ee74f81039cfdccd294440813a1a2badfc0b`. The installed Edge 3400
runs pfSense Plus 26.10 snapshot `20261209184912` with FreeBSD ABI 1600028.
Netgate's exact private source and build configuration are unavailable, so
hardware boot tests demonstrate practical compatibility, not a guaranteed
binary ABI for future releases.

## Series and hardware results

- `pcie-stability-1600028/`: removes the unconditional C62x 256-byte PCIe
  maximum payload override. The Edge 3400 path then remains at the platform's
  128-byte setting. Four AES-256-GCM IPsec peers passed first traffic and a
  short eight-stream load test with no MCE or QAT heartbeat failure. The prior
  stock 256-byte setting reproduced a Bank 6 MCE on first protected traffic.
  Long-term causality and stability remain to be established.
- `correctness-1600028/`: 16 commits covering attach and teardown cleanup,
  DMA mapping failures, ring offsets, error returns, accelerator mapping,
  and OCF session lifetime. A complete four-module bundle booted on the Edge.
  AES-GCM known-answer tests, controlled failure injection, repeated restart,
  and four-peer IPsec checks passed. Independent physical fault-path tests
  were subsequently run on both Edge 680s and the Edge 3400. See
  `../qat-build/UNPUBLISHED-QAT-TEST-TRACKER.md` for per-fix evidence and
  limits; several rows still need dedicated proof before upstream review.
- `performance-experimental-1600028/`: optional batching, crypto-instance
  distribution, interrupt timer, and ring-depth changes. They were built and
  measured, but none improved the tested IPsec workload. The final clean
  bundle excludes these experiments.
- `audit-followup-1600028/`: two subsequent fixes. Heartbeat arrays now span
  the highest enabled acceleration-engine ID, so sparse masks cannot skip a
  high-numbered engine or index past a count-sized array. Transient OCF
  resource pressure now returns `ERESTART` to OpenCrypto and wakes its blocked
  queue with `crypto_unblock()` on completion, with a timed fallback for a
  completion race. The normal-size bundle booted and passed short direct and
  four-peer IPsec checks. A separate one-cookie diagnostic build forced
  184,183 OpenCrypto blocks during a 32-worker run without unexpected request
  errors. This diagnostic build is not suitable for service. Sparse-mask
  hardware and long-duration backpressure tests remain outstanding.

The original clean bundle is `../qat-build/lifecycle-clean.tar`, installed in
the recursive `qat-lifecycle-clean-20261212` boot environment. Its direct QAT
AES-128-GCM result was 4.465 Gb/s at 1,400 bytes with eight workers and
25.177 Gb/s at 16 KiB. Four-peer AES-256-GCM IPsec delivered 3.341 Gb/s
forward / 1.573 reverse; AES-128-GCM delivered 3.356 / 1.539. These short
tunnel results are close enough to be test variation. The single six-vCPU
D-1528 peer VM may limit tunnel throughput. Direct cryptodev results are
accelerator-only and cannot be presented as routed IPsec throughput.

The audit follow-up bundle is `../qat-build/qat-audit-followup.tar`, tested in
the recursive `qat-audit-followup-20261212` boot environment. Its direct
AES-128-GCM result was 4.404 Gb/s with eight workers at 1,400 bytes;
four-peer AES-256-GCM IPsec was 3.353/1.555 Gb/s forward/reverse. These are
within short-run variation of the original clean bundle.

The Edge 680 uses an Atom C3000/C3958, which shares the QAT common stack but
requires the C3xxx hardware path. The C62x-specific MPS change does not
automatically apply. Verify each 680's PCI ID, installed kernel package,
module dependencies, and baseline before installing a build there.

- `edge680-c3xxx-1600028/`: two C3xxx-specific source changes were added on
  branch `codex/qat-c3xxx-edge680-1600028`. The first removes the unconditional
  256-byte PCIe maximum-payload override so the PCI core retains the platform
  setting. The second moves the mutable arbiter mapping from file scope into
  each accelerator's hardware data. The full four-module candidate built with
  LLVM 21 and is packaged in `../qat-build/qat-edge680-candidate.tar`. It has
  **not** booted on an Edge 680. Check its actual PCI ID and exact kernel ABI
  before attempting a load. The current bundle targets FreeBSD ABI 1600028;
  it cannot be used unchanged with a FreeBSD 15.1 installer.
- `edge680-c3xxx-freebsd15.1/`: the same two C3xxx fixes plus the required
  per-device field were applied to official FreeBSD 15.1-RELEASE source. The
  four-module `../qat-build/edge680-freebsd15-candidate.tar` built and loaded
  in the FreeBSD 15.1 VM. That VM has no QAT hardware, and this focused build
  does not yet include the separate FreeBSD 16 common fixes.

The subsequent `edge680-correctness-freebsd15.1/` adaptation and diagnostic
bundle port the applicable common correctness fixes to FreeBSD 15.1.
Both physical 680s booted that bundle, passed controlled faults, and were
restored to normal boot environments. A matched control that omitted only
Q15/Q16 reproduced both defects independently on A and B; see
`../qat-build/results/q15-q16-physical-control-20261213.md`. The Edge 3400
fixed-side C62x results and normal-BE restoration are in
`../qat-build/results/edge3400-qat-unpublished-correctness-20261213.md`.

The two PCIe MPS fixes were submitted separately in the user's first
FreeBSD pull request and are outside the unpublished correctness worklist.
The exact Netgate source remains unavailable; review any later fix against
its source before pfSense-specific deployment. Keep IPsec-MB disabled, as
requested.
