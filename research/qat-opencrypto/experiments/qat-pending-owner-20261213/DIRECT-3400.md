# Physical 3400: exclusive-owner submission control

Immutable mode 1/0/1/0 with a module reload and drained sessions between modes.
Pending queue enabled; inline budget 8; credit threshold 32; native backpressure off.
AES-GCM, 1400-byte buffers, three seconds per case, two repetitions per mode.
Unmodified core: FreeBSD 15.1 on each 680; installed pfSense kernel on the 3400.

| AES bits | Threads | Direction | Mutex Gb/s | Owner Gb/s | Change |
|---|---:|---|---:|---:|---:|
| 128 | 1 | encrypt | 0.5772 | 0.5754 | -0.31% |
| 128 | 1 | decrypt | 0.5923 | 0.6014 | +1.54% |
| 128 | 8 | encrypt | 4.4769 | 4.4872 | +0.23% |
| 128 | 8 | decrypt | 4.5178 | 4.5527 | +0.77% |
| 128 | 32 | encrypt | 11.3601 | 11.2362 | -1.09% |
| 128 | 32 | decrypt | 11.3760 | 11.4395 | +0.56% |
| 256 | 1 | encrypt | 0.5234 | 0.5230 | -0.07% |
| 256 | 1 | decrypt | 0.5179 | 0.5203 | +0.45% |
| 256 | 8 | encrypt | 4.3529 | 4.3787 | +0.59% |
| 256 | 8 | decrypt | 4.3879 | 4.3982 | +0.23% |
| 256 | 32 | encrypt | 11.1735 | 11.4496 | +2.47% |
| 256 | 32 | decrypt | 11.4233 | 11.4699 | +0.41% |

All 48 cases completed without reported cryptographic errors.
These are short-run direct QAT results, not IPsec throughput or hardware ceilings.
Two repeats do not establish a confidence interval. The synchronous fixture limits
outstanding requests to approximately the thread count and does not replace
ring-saturation, concurrent rekey, reset recovery, or network-order validation.
Process CPU time excludes some interrupt/kernel work and is not total-device power.
Source: `owner-direct-3400-20261213-181042`. Raw cases and controls are retained.
