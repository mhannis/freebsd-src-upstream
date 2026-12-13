# Bounded inline drain: rejected in the tested forward fixture

Source: `pending-traffic-a-forward-20261213-182043`.
Same module and immutable owner mode1 throughout. Only A's inline budget
changed 0/8/0/8; threshold32, native0 and pending1 remained fixed. In owner
mode, pending1 is redundant because ownership always applies. Both peers'
child/direction SPI identities and all sixteen TCP tuples were verified
unchanged. Post-rekey A placement was 11/5, not an assumed balanced 8/8.
B and the 3400 remained unchanged. Sixteen flows offered 5 Gb/s aggregate
for 30 seconds per trial, with 80 loaded pings per peer.

| Inline budget | A Gb/s | B Gb/s | A ping p95 ms | A worker runs | Aggregate TCP retransmits |
|---|---:|---:|---:|---:|---:|
| 0 | 2.4998 | 2.4998 | 2.79 | 602674 | 355 |
| 8 | 2.2208 | 2.4997 | 3.06 | 53110 | 96 |
| 0 | 2.3721 | 2.4998 | 3.48 | 524366 | 489 |
| 8 | 2.2247 | 2.4998 | 2.22 | 54889 | 325 |

A mean delivery fell from 2.4359 to 2.2227 Gb/s, **8.75% worse**. Both enabled
runs were below both controls, while B stayed at its offered rate. Worker
handoffs fell about 90%, but that mechanism did not yield better delivery.
Lower retransmission counts also do not offset transferring less traffic.
All pings returned. No new QAT admission-full or terminal-error counts, router
IPv4/ESP queue drops, or heartbeat failures appeared in these four trials.

This is a repeatable negative result in this fixture, not proof that every
workload or device loses 8.75%. Scheduling interference with packet processing
and completion ordering need profiling; neither is established by these counts.
The existing retirement/full-queue behavior during rekeys is a separate issue.

## Decision and final lab state

Inline drain is rejected for default use and set to zero on all three lab
devices. The rejection was measured on A; disabling it elsewhere is a
conservative default, not a claim of measured regressions on B or the 3400.
Immutable exclusive-owner mode1 remains loaded for further isolated research.
The requested pending selector is zero but owner mode still forces ownership.
All 16 child SAs remain installed; pending work and deferred sessions drained,
active QAT sessions were A16/B16/3400=32, and heartbeat failures remained zero.
Core kernels and boot fallback policy are unchanged by this final adjustment.

The direct mutex-omission gains in DIRECT-A/B/3400 were measured with inline8
fixed in BOTH modes. They cannot be advertised as measured gains for this final
inline0 state or for the entire prototype versus stock. No default deployment
or upstream submission is approved by these experiments.

Next acceptance work should isolate retirement-owner handoff latency during
rekey and profile the inline scheduling regression before changing more code.
The one-tick deferred reclaim deadline is a concrete source path to measure,
not yet a proven explanation of the observed packet drops. Hardware reset
recovery and independent ESP-order evidence also remain outstanding.
