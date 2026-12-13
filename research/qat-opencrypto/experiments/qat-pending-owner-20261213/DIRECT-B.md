# Physical B: exclusive-owner submission control

Immutable mode 1/0/1/0 with a module reload and drained sessions between modes.
Pending queue enabled; inline budget 8; credit threshold 32; native backpressure off.
AES-GCM, 1400-byte buffers, three seconds per case, two repetitions per mode.
Unmodified core: FreeBSD 15.1 on each 680; installed pfSense kernel on the 3400.

| AES bits | Threads | Direction | Mutex Gb/s | Owner Gb/s | Change |
|---|---:|---|---:|---:|---:|
| 128 | 1 | encrypt | 0.6239 | 0.6341 | +1.63% |
| 128 | 1 | decrypt | 0.6317 | 0.6228 | -1.41% |
| 128 | 8 | encrypt | 4.5409 | 4.5468 | +0.13% |
| 128 | 8 | decrypt | 4.5582 | 4.5822 | +0.53% |
| 128 | 32 | encrypt | 8.4241 | 8.6003 | +2.09% |
| 128 | 32 | decrypt | 8.2373 | 8.4030 | +2.01% |
| 256 | 1 | encrypt | 0.6067 | 0.6177 | +1.82% |
| 256 | 1 | decrypt | 0.6148 | 0.6113 | -0.57% |
| 256 | 8 | encrypt | 4.4228 | 4.4525 | +0.67% |
| 256 | 8 | decrypt | 4.4373 | 4.4598 | +0.51% |
| 256 | 32 | encrypt | 8.4255 | 8.6016 | +2.09% |
| 256 | 32 | decrypt | 8.2495 | 8.3544 | +1.27% |

All 48 cases completed without reported cryptographic errors.
These are short-run direct QAT results, not IPsec throughput or hardware ceilings.
Two repeats do not establish a confidence interval. The synchronous fixture limits
outstanding requests to approximately the thread count and does not replace
ring-saturation, concurrent rekey, reset recovery, or network-order validation.
Process CPU time excludes some interrupt/kernel work and is not total-device power.
Source: `owner-direct-b-20261213-180624`. Raw cases and controls are retained.
