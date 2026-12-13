# Physical QAT / OpenCrypto research log

Maintained research checkpoint for Mark Hannis's FreeBSD QAT work on two
physical Dell Edge 680 appliances (Atom C3958 / C3xxx QAT) and one Edge 3400
(Xeon D-2145NT / C62x QAT). This is an experimental patch/evidence archive,
not an installable release or a claim that every change is upstream-ready.

The active initial upstream submission is [FreeBSD PR #2637](https://github.com/freebsd/freebsd-src/pull/2637),
containing only the two PCIe MPS fixes. Its scope and DCO approvals are unchanged.
Arbiter/heartbeat changes remain on the separate review branch. This research
branch starts at that branch's commit `23def048f15453ccd27d3797c9183e825e1dc46b`;
its `sys/` tree is not silently replaced by these experimental source snapshots.

## Read first

* [Status and limitations](STATUS.md)
* [Driver-only plan using stock OpenCrypto](reports/QAT-DRIVER-ONLY-PLAN.md)
* [Driver-only pending queue implementation](experiments/qat-pending-20261213/REVIEW.md)
* [Pending queue traffic controls](experiments/qat-pending-20261213/TRAFFIC.md)
* [Ring-credit wake experiment](experiments/qat-pending-credits-20261213/REVIEW.md)
* [Linux/Intel design review](reports/LINUX-INTEL-QAT-REVIEW.md)
* [Further Linux review after physical owner tests](reports/LINUX-INTEL-QAT-FOLLOWUP.md)
* [Physical interrupt moderation and CPU placement](reports/QAT-HARDWARE-CONTROLS.md)
* [Low-level C3xxx/C62x hardware-interface audit](reports/QAT-HARDWARE-INTERFACE-AUDIT.md)
* [Exclusive-owner submission experiment](experiments/qat-pending-owner-20261213/REVIEW.md)
* [Second physical 680 correctness results](reports/B-CORRECTNESS.md)
* [Physical correctness tracker](reports/UNPUBLISHED-QAT-TEST-TRACKER.md)
* [Instance-selection experiment](experiments/qat-instance-balance-20261213/REVIEW.md)
* [Native retry lock contention](experiments/qat-retry-notification-20261213/REVIEW.md)
* [Blocked-queue scan candidate](experiments/ocf-blocked-fastpath-20261213/REVIEW.md)
* [Combined-candidate acceptance](reports/COMBINED-ACCEPTANCE.md)
* [Rekey and remaining-loss follow-up](reports/FOLLOWUP-VALIDATION.md)
* [Fixed TCP tuple controls](reports/FIXED-FLOW-CONTROLS.md)
* [Fixed-flow blocked-scan confirmation](reports/FIXED-FLOW-BLOCKED.md)
* [Reverse flow-placement diagnostic](reports/REVERSE-FLOW-PLACEMENT.md)
* [Queue controls with a loss-producing flow set](reports/LOSSY-FLOW-QUEUE.md)
* [QAT completion-batch diagnostic](reports/QAT-CALLBACK-BATCHES.md)
* [Loss timing during steady traffic](reports/LOSS-TIMELINE.md)
* [Sanitized measurements](measurements/) and [artifact hashes](artifact-hashes.json)
* [Historical patch series](historical-patches/README.md)
* [Reproduction and review requirements](REPRODUCING.md)

Source snapshots, incremental diffs, build scripts and standalone diagnostic
test programs are retained beside their reports. `manifest.json` hashes the
published text. Historical patch directories preserve their original chronology;
later review corrections supersede older drafts. In particular, the final
heartbeat review uses physical engine count, not just highest-enabled-engine ID.

## Measurement rules

The two 680s are IPsec peers of the 3400. A D-1528-hosted VM is a plaintext
generator/receiver only. End-to-end rates are not direct QAT rates or proven
hardware ceilings. Keep same-binary controls, both directions, CPU/queue/drop
observations, correctness, and return controls. Recreated SAs change SPIs and
flow hashing. Equal instance session counts do not guarantee equal packet load.
Tests ran on isolated lab networks; QAT remained enabled and IPsec-MB disabled.

Only sanitized measurements and source are published here. Operational access
helpers, credentials, production configuration, packet captures and unfiltered
crash/console dumps remain in the protected local workspace. Binary hashes
identify exact local artifacts; binaries are not advertised as generic pfSense
downloads. The exact Netgate kernel source/configuration is unavailable, so the
new OpenCrypto core is physically tested on FreeBSD 15.1 A and B, not transplanted
into pfSense. The established QAT-module build environment is tracked separately.

## Development and review disclosure

These investigations, code changes, harnesses and reports were AI-assisted by
OpenAI Codex, with Mark directing scope and operating physical equipment.
Mark reviewed and signed off the initial two MPS commits. The experiments in
this checkpoint have **not** received a new human DCO sign-off or upstream
review approval. Physical test coverage is stated per experiment, not inferred
from compilation or from another hardware family. Failed experiments are
retained to prevent repeating them or accidentally promoting them.
