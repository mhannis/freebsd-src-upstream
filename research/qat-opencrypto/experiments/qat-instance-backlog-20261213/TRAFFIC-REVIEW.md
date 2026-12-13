# Prepared-cookie FIFO: traffic acceptance record

This experiment is **not accepted for production or upstream submission**.
The physical reference and lifecycle tests in DESIGN.md passed, but the first
matched traffic matrix found a performance regression. No DCO or PR added.

## Physical 680 A, compatibility mode, same runtime module

Evidence: `../../results/retransmission-path-20261213/fifo-a-forward-20261213-140711`.
AES-256-GCM, 16 child SAs (eight per 680), 35 seconds per trial, unpaced
corrected iperf client. Only A's FIFO selector changes, off/on/off/on.
Native backpressure is zero throughout; no forced queue admission. B and
3400 remain unchanged controls; production VLANs remain isolated.

| FIFO | Aggregate Gb/s | TCP retransmits | A ring retry attempts | A cookie allocation retries | Queued requests completed |
|---|---:|---:|---:|---:|---:|
| off | 6.564061 | 101093 | 2038400 | 0 | 0 |
| on | 6.090431 | 33776 | 6702028 | 1409381 | 8466025 |
| off | 6.514675 | 70446 | 1452322 | 0 | 0 |
| on | 6.037285 | 60516 | 6233030 | 1194235 | 7959231 |

No queued submission errors, QAT heartbeat failures, 3400 IPv4/ESP queue
drops, peer bad-auth failures or peer replay rejections were observed.
All retained requests drained. A's 100 loaded pings returned in every run;
B received 100/100/99/97. Loaded A p95 was 30.7/18.5/18.3/24.2 ms: no
consistent tail-latency win. Retry counts are attempts, not unique packets.

The mean throughput falls about 7.3% with FIFO enabled. The lower retransmit
counts do not make this a successful overall fix. Under sustained pressure
the finite prepared-cookie pool fills, so compatibility EAGAIN remains a
possible reordering path. This candidate cannot claim to eliminate it.

Per-peer delivered Gb/s isolates that regression to A: 3.3346/2.8772/
3.2746/2.8002, while unchanged B stays 3.2295/3.2132/3.2401/3.2371.
A's mean decrease is about 14.1%; aggregate throughput understates it.
The candidate remains confined to A until this is resolved.

## Reverse ordering control

`fifo-a-reverse-20261213-141045` used the same four selector states and
35-second reverse runs, with header-only captures of A's a01/a02 ESP output.
All four captures reported zero kernel capture drops. Packet record and
timestamp order produced the same results.

| FIFO | Aggregate Gb/s | QAT ring retry attempts | FIFO completed | a01 / a02 late ESP packets |
|---|---:|---:|---:|---:|
| off | 7.141297 | 213 | 0 | 0 / 21 |
| on | 6.888825 | 0 | 0 | 0 / 0 |
| off | 7.082593 | 780 | 0 | 0 / 60 |
| on | 7.411371 | 10065 | 11965 | 0 / 0 |

The final queue-enabled run exercises real pressure: 11,965 retained
requests completed, 10,065 enqueue retry attempts, zero late packets among
4,914,488 packets across the two sampled SAs. No cookie exhaustion occurred
in these reverse trials. This supports the FIFO's intended ordering behavior
for retained requests, but not every SA or cookie-exhaustion path. Trial 2
did not exercise backpressure and cannot establish the fix by itself.

TCP retransmissions remained 41,586/42,578/43,318/41,896; 3400 ESP queue
drops were 601/1,430/1,564/850. These are separate end-to-end loss mechanisms.
Capture adds work; do not compare these rates directly to uncaptured runs.

## Follow-up notification experiment details

The first implementation calls the shared taskqueue enqueue path on each
completion while any backlog exists, and arms the fallback on every append.
FreeBSD's `subr_taskqueue.c` coalesces task execution but still takes the
taskqueue lock for every enqueue. The single shared task worker also services
all QAT instances; this may limit scaling and is not yet isolated by measurement.

`coalescing/notification-only.patch` is a separate switchable experiment:

- Reserve at most one immediate worker notification until the worker starts.
- Clear the reservation before inspecting any instance queue.
- Arm the fallback when an instance FIFO first becomes nonempty; keep the
  worker's independent fallback while anything remains pending.
- Record immediate notification and worker execution counts.

The successful reservation is followed by enqueue before its producer returns.
The worker's early clear allows concurrent completions to request another pass.
The one-tick fallback remains independent. Existing active-session and task
drain protection remains in force. This reasoning is not a substitute for
forced-queue correctness, lifecycle, and matched off/on hardware tests.

The 15.1 build completed without warnings/errors. SHA-256:
`2403b12b440f4daa3e7928edd11dfd6f4531d82f1aeb3f70ecd9bb04649f1083`.
Runtime selector `hw.qat_backlog_coalesce` defaults to zero. FIFO v1 source,
binary and evidence are preserved. The follow-up has not yet been accepted.

### Coalescing result: rejected, runtime rollback completed

Reference/lifecycle suites `backlog-a-correctness-20261213-141620` and
`backlog-a-lifecycle-20261213-141733` passed with coalescing enabled: 27,360
shared-session reference operations, 912 rejected invalid tags, additional
direct benchmarks, and disable/re-enable checks. All queues drained.

`coalesce-a-forward-20261213-141841`: same runtime module and SAs, FIFO
enabled throughout, native backpressure off, notifications off/on/off/on.

| Coalesce | Aggregate Gb/s | TCP retransmits | A p95 ms | Immediate notifications / worker runs |
|---|---:|---:|---:|---:|
| off | 6.849788 | 21583 | 168.0 | 1927023 / 1086493 |
| on | 6.768960 | 42891 | 80.7 | 1996588 / 1998181 |
| off | 6.690962 | 35667 | 74.0 | 2039992 / 1169618 |
| on | 5.948254 | 11614 | 4308.0 | 160605 / 160752 |

No crypto errors or heartbeat failures were observed, but one enabled trial
had multi-second latency. The experiment provides no consistent throughput
or latency improvement and is rejected. It does not by itself prove that
notification coalescing caused that outlier: changing SAs for the new module
also changed loaded post-decrypt workstreams relative to the v1 matrix.
Do not compare whole-binary rates across those different SA placements.

Both prototypes were unloaded from A. Runtime rollback is the previously
validated module, SHA-256
`67a37264ff52fa15f9d259ecb16749640960441b35a2fd2c393b15c499f8c520`,
with native backpressure enabled and the fixed OpenCrypto experimental
kernel retained. Boot module was never replaced. Sixteen child SAs were
restored. B and the 3400 never loaded these prototypes.

The next independent experiment uses that restored module and compares all
eight post-decrypt worker masks, since the earlier single-worker placement
does not cover different SPI assignments after tunnel recreation.
