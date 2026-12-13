# Stock-core QAT pending-queue traffic evidence

Only completed fixed-tuple, unchanged-SPI comparisons are included.

## pending-traffic-a-forward-20261213-170759

Selector: `hw.qat_pending_enable`.

| Selector | A Gb/s | B Gb/s | A TCP retransmits | A p95 ms | Queue full | Retry attempts | Worker runs |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 3.0661 | 3.8782 | 17086 | 10.3 | 0 | 0 | 0 |
| 1 | 2.9940 | 3.8874 | 17142 | 34.5 | 0 | 0 | 550127 |
| 0 | 3.0558 | 3.8352 | 29238 | 66.9 | 0 | 0 | 0 |
| 1 | 2.9674 | 3.8751 | 6931 | 40.9 | 0 | 0 | 526116 |

A mean delivery change: -2.62%. This is within this fixture, not a comparison across different SA sets.

## pending-traffic-a-forward-20261213-171202

Selector: `hw.qat_pending_enable`.

| Selector | A Gb/s | B Gb/s | A TCP retransmits | A p95 ms | Queue full | Retry attempts | Worker runs |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 2.6456 | 3.9669 | 119198 | 9.14 | 0 | 0 | 0 |
| 1 | 2.5383 | 3.8917 | 3503 | 9.43 | 3683 | 3877882 | 3940846 |
| 0 | 2.6839 | 3.9316 | 121935 | 6.65 | 0 | 0 | 0 |
| 1 | 2.4681 | 3.9778 | 2645 | 11.2 | 2668 | 3908315 | 3926517 |

A mean delivery change: -6.06%. This is within this fixture, not a comparison across different SA sets.

## pending-traffic-a-forward-20261213-171825

Selector: `hw.qat_pending_minfree`.

| Selector | A Gb/s | B Gb/s | A TCP retransmits | A p95 ms | Queue full | Retry attempts | Worker runs |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 2.4480 | 3.9632 | 3042 | 9.18 | 3385 | 3994541 | 4011358 |
| 32 | 2.9370 | 3.9788 | 3203 | 8.1 | 3437 | 34282 | 222804 |
| 0 | 2.4566 | 3.9649 | 2686 | 10.2 | 3254 | 3886042 | 3925210 |
| 32 | 2.9357 | 3.9332 | 4686 | 12.8 | 3567 | 33559 | 232377 |

A mean delivery change: 19.74%. This is within this fixture, not a comparison across different SA sets.

## pending-traffic-a-forward-20261213-172202

Selector: `hw.qat_pending_enable`.

| Selector | A Gb/s | B Gb/s | A TCP retransmits | A p95 ms | Queue full | Retry attempts | Worker runs |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 2.6884 | 3.8787 | 121425 | 7.78 | 0 | 0 | 0 |
| 1 | 2.9277 | 3.9235 | 4005 | 20.6 | 4259 | 33567 | 239319 |
| 0 | 2.6953 | 3.8774 | 110476 | 15.2 | 0 | 0 | 0 |
| 1 | 2.9306 | 3.9185 | 3191 | 10.8 | 3649 | 33394 | 231705 |

A mean delivery change: 8.82%. This is within this fixture, not a comparison across different SA sets.

## pending-traffic-a-forward-20261213-173139

Selector: `hw.qat_pending_enable`.

| Selector | A Gb/s | B Gb/s | A TCP retransmits | A p95 ms | Queue full | Retry attempts | Worker runs |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 2.1271 | 2.4998 | 7 | 20.0 | 0 | 0 | 0 |
| 1 | 1.8766 | 2.4997 | 20 | 30.2 | 0 | 14 | 249150 |
| 0 | 2.1088 | 2.4998 | 3 | 36.1 | 0 | 0 | 0 |
| 1 | 2.1533 | 2.4998 | 0 | 28.9 | 0 | 23 | 400446 |

A mean delivery change: -4.87%. This is within this fixture, not a comparison across different SA sets.

## pending-traffic-a-forward-20261213-182043

Selector: `hw.qat_pending_inline`.

| Selector | A Gb/s | B Gb/s | A TCP retransmits | A p95 ms | Queue full | Retry attempts | Worker runs |
|---|---:|---:|---:|---:|---:|---:|---:|
| 0 | 2.4998 | 2.4998 | 8 | 2.79 | 0 | 19 | 602674 |
| 8 | 2.2208 | 2.4997 | 10 | 3.06 | 0 | 0 | 53110 |
| 0 | 2.3721 | 2.4998 | 306 | 3.48 | 0 | 0 | 524366 |
| 8 | 2.2247 | 2.4998 | 3 | 2.22 | 0 | 0 | 54889 |

A mean delivery change: -8.75%. This is within this fixture, not a comparison across different SA sets.

## Interpretation and limits

The initial 8/8 balanced-session comparison had no QAT ring/cookie/session
retry increments in traffic. Its pending worker therefore adds scheduling
without treating an exercised resource shortage. The separate 16/0 fixture
does exercise real ring pressure. Version 1 reduces retransmissions there
but loses delivery and introduces explicit ENOBUFS admission drops; it fails
performance acceptance and is not approved for deployment on other appliances.

The ring-credit revision improved A delivery by 19.74% versus the first queue
in a same-module 0/32/0/32 comparison. A subsequent queue-off/on/off/on control
with threshold 32 held fixed improved A delivery by 8.82% versus ordinary
compatibility submission (means 2.6919 to 2.9292 Gb/s). This is concentrated-
session evidence only. Saturation still caused explicit full-queue drops and
latency was not uniformly lower. Independent ESP ordering captures and broader
normal-load acceptance remain necessary; no production-ready claim follows.

The completed balanced paced-forward return control (173139) delivered
2.1180 Gb/s through A with the queue disabled and 2.0150 Gb/s enabled,
a 4.87% mean regression with substantial trial variability. No queue-full
drops occurred. This prevents accepting the credit candidate as a general
performance improvement despite the concentrated-load gain.

The reverse matrix 173820 completed traffic but failed its final positional
SPI comparison. A's SPI set was unchanged; presentation order was not a sound
identity check. B's before snapshot was not persisted before the assertion,
so this matrix remains excluded. The revised harness saves both initial
snapshots and compares each child/reqid/direction mapping, not display order.

Queue counters count submission attempts separately from unique admissions.
Injected correctness failures precede traffic; the table reports deltas only.
Lower retransmissions alone do not establish a win. These are A-only module
controls with B and the 3400 unchanged during each matrix; not hardware ceilings.
The new instance-local worker and single preparation owner have costs that are
not attributed to any one component without profiling. No OpenCrypto patches
are loaded on A in these tests.
