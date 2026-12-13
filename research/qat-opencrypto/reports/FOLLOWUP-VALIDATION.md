# Rekey robustness and remaining loss — 2026-12-13

The retained experimental A kernel is `bc77667a...`; QAT module is
`b6137256...`, with blocked scan, native backpressure, admission fairness and
least-session placement enabled. Completion coalescing begins and ends off.
B and 3400 driver/core binaries remain unchanged. This continues the exact
builds recorded in COMBINED-ACCEPTANCE.md; no new throughput patch is claimed.

## Repeated rekeys

Three additional rounds of eight A child rekeys were reported successful by
swanctl. Thirty-second unpaced forward trials followed each round and the
starting state. SPI/RSS hashes change with rekeys, so this is a robustness
check, not an isolated estimate of session-placement cost.

| Cycle | Final session counts | A Gb/s | B Gb/s | Total Gb/s | A p95 ms | Router IPv4/ESP drops |
|---|---|---:|---:|---:|---:|---:|
| 0 | 11/5 | 3.848 | 3.203 | 7.051 | 7.89 | 0/0 |
| 1 | 5/11 | 3.247 | 3.232 | 6.480 | 43.7 | 0/0 |
| 2 | 8/8 | 3.393 | 3.234 | 6.626 | 16.1 | 0/0 |
| 3 | 10/6 | 3.688 | 3.208 | 6.895 | 45.6 | 521/521 |

The preceding collapse did not recur in these four trials. An uneven count
alone did not predict throughput: 11/5 was the fastest trial. A lost one of
150 pings in cycle 1; all other cycle/peer samples received 150. No observed
heartbeat, ESP authentication/replay, fragmentation or peer receive-miss
increments occurred. Retiring old SAs temporarily raised session counts;
each trial returned to 16 active sessions. The all-SPIs-changed verification
belongs to the preceding sixteen-child test; these additional rounds rely
on swanctl completion reports and session/counter readbacks.

## Reverse-stage attribution

Two 30-second trials offered 5 Gb/s, with the corrected iperf 3.22.1 client
and Linux receiver LRO enabled. No tuning changes between these trials.

| Trial | Received Gb/s | Retransmits | Router IPv4/ESP drops | WAN RX out-of-buffer | VM client RX drops |
|---|---:|---:|---:|---:|---:|
| 1 | 5.000662 | 1623 | 1043/1042 | 463 | 0 |
| 2 | 5.000722 | 1126 | 1061/1061 | 26 | 0 |

All IPv4 queue drops were in workstream 8 in trial 1 and workstream 2 in
trial 2. Each processed about 2.79 million queued packets during its trial.
QAT enqueue, cookie and session retry deltas were zero on the 3400; A's
enqueue retry delta was also zero. B's baseline does not expose this OID:
its retry count is unavailable, not zero. The collector initially assumed
it existed; collection was corrected using retained snapshots, without
rerunning trial 1, then trial 2 completed normally.

VM client receive drops, ESXi physical receive misses/CRC errors and
Mellanox TX drops/CRC errors remained zero. ESXi second-ring out-of-buffer
counts rose without client drops and are not labelled packet loss. The
router receive and post-decrypt software queues are demonstrated loss points
in these trials. ESP and IPv4 queue counters overlap; do not add them or
claim every TCP retransmission was attributed to one exact dropped packet.
This is distinct from the earlier observed crypto retry/reordering defect.

## Callback coalescing after the blocked-scan fix

Same SAs, kernel and module; only the existing callback-coalescing selector
changed on/off/on/off. Forty seconds per unpaced forward trial.

| Coalescing | A Gb/s | B Gb/s | Total Gb/s | A p95 ms | Retransmits |
|---|---:|---:|---:|---:|---:|
| 1 | 3.949 | 3.211 | 7.159 | 12.0 | 56874 |
| 0 | 3.882 | 3.200 | 7.082 | 47.6 | 51948 |
| 1 | 3.051 | 3.202 | 6.253 | 74.4 | 52679 |
| 0 | 3.764 | 3.205 | 6.968 | 66.6 | 53937 |

No repeatable benefit was established. B remained near 3.20 Gb/s while A
varied; the second enabled trial was the slowest. Retain coalescing disabled.
All A ping samples returned; B received 119/120, 120/120, 118/120 and 118/120.
The final disabled trial recorded 127 router IPv4/ESP queue drops, the
others zero. These results do not erase the earlier negative control on
the pre-fastpath kernel.

## Real-QAT asymmetric close/refill correctness

Eight runs (four each AES-128/256-GCM) created 32 sessions, released alternate
creation slots to produce 16/0 or 0/16 occupancy, then refilled to 16/16.
All 30,720 encrypt/decrypt operations matched independent OpenSSL references;
all 1,024 deliberately corrupted tags were rejected. Every run returned
active and per-instance counts to zero, with no observed heartbeat failure.
This tests selection/accounting and cryptographic results, not arbitrary
concurrent teardown or absence of every leak.

The first attempt found `/dev/crypto` absent after the prior reboot, before
any cryptographic test ran. The harness now loads the matching cryptodev
module when needed. Lab IPsec was restored after both attempts; final A
readback was 16 crypto sessions at 8/8 and eight installed child SAs.

## Remaining work

The post-decrypt queue is now a measured loss point with the corrected
generator. Completed 1000/2048/1000/2048 queue-limit controls with fixed
TCP tuples sustained 5 Gb/s without software drops at either size; this
does not justify a larger queue. The original 1000 limit is restored.
See FIXED-FLOW-CONTROLS.md and FIXED-FLOW-BLOCKED.md for the method correction
and separately confirmed blocked-scan improvement. Broader
B/C62x candidate deployment and matched pfSense core validation remain
outstanding. No new DCO sign-off or upstream submission is included.
