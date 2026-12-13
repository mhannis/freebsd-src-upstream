# Physical A: exclusive-owner submission control

Immutable mode 1/0/1/0 with a module reload and drained sessions between modes.
Pending queue enabled; inline budget 8; credit threshold 32; native backpressure off.
AES-GCM, 1400-byte buffers, three seconds per case, two repetitions per mode.
Unmodified core: FreeBSD 15.1 on each 680; installed pfSense kernel on the 3400.

| AES bits | Threads | Direction | Mutex Gb/s | Owner Gb/s | Change |
|---|---:|---|---:|---:|---:|
| 128 | 1 | encrypt | 0.6201 | 0.6245 | +0.71% |
| 128 | 1 | decrypt | 0.6289 | 0.6216 | -1.17% |
| 128 | 8 | encrypt | 4.4922 | 4.5199 | +0.62% |
| 128 | 8 | decrypt | 4.5218 | 4.5392 | +0.39% |
| 128 | 32 | encrypt | 7.9713 | 8.3048 | +4.18% |
| 128 | 32 | decrypt | 7.9600 | 8.1262 | +2.09% |
| 256 | 1 | encrypt | 0.6121 | 0.6087 | -0.56% |
| 256 | 1 | decrypt | 0.6081 | 0.6122 | +0.68% |
| 256 | 8 | encrypt | 4.3882 | 4.4041 | +0.36% |
| 256 | 8 | decrypt | 4.3859 | 4.4075 | +0.49% |
| 256 | 32 | encrypt | 8.0507 | 8.3165 | +3.30% |
| 256 | 32 | decrypt | 7.9141 | 8.1447 | +2.91% |

All 48 cases completed without reported cryptographic errors.
These are short-run direct QAT results, not IPsec throughput or hardware ceilings.
Two repeats do not establish a confidence interval. The synchronous fixture limits
outstanding requests to approximately the thread count and does not replace
ring-saturation, concurrent rekey, reset recovery, or network-order validation.
Process CPU time excludes some interrupt/kernel work and is not total-device power.
Source: `owner-direct-a-20261213-175804`. Raw cases and controls are retained.
