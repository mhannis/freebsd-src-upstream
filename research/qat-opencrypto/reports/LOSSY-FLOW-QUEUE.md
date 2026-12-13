# Queue-limit return control with a loss-producing flow set

Port base 44000 had previously produced software-queue loss at limit 1000.
The next comparison holds sixteen verified TCP tuples, both peers' SPI sets,
kernels, drivers and offered rate fixed. Sixteen streams offer 5 Gb/s for
30 seconds per trial in reverse, through the 3400 to the plaintext VM.
Only the router IPv4 input queue limit changes 1000/2048/1000/2048. All
100 pings per peer must return for the loaded-latency check.

| Limit | Received Gb/s | Retransmits | IPv4/ESP drops | WAN no-buffer | A p95/max ms | B p95/max ms |
|---|---:|---:|---:|---:|---:|---:|
| 1000 | 5.000176 | 804 | 1332/1332 | 0 | 0.962/2.43 | 1.31/4.83 |
| 2048 | 5.000644 | 2944 | 0/0 | 178 | 0.977/4.07 | 0.81/1.38 |
| 1000 | 5.000381 | 0 | 0/0 | 0 | 1.01/5.86 | 1.46/3.48 |
| 2048 | 5.000471 | 1354 | 0/0 | 1221 | 1.17/6.94 | 1.18/4.78 |

All 100 pings per peer returned in each trial. The harness restores queue
limit 1000 after the comparison and the test namespace's original TIME_WAIT
reuse setting; the host namespace remains unchanged. The separate report
records any later retained setting decision. The return-to-1000 trial had
zero queue drops and zero retransmissions, so this comparison does not
demonstrate a repeatable queue-size benefit. The 2048 trials had separate
WAN NIC no-buffer increments. Keep limit 1000; do not call 2048 a fix.
This is a runtime buffering
comparison, not a new QAT/OpenCrypto code fix or a throughput-capacity claim.
IPv4 and ESP queue-drop counters overlap; NIC no-buffer is a distinct stage.
Small ping samples do not rule out rare latency outliers or replace an
application latency distribution.

Source: fixed-flow-queue-20261213-160857 and qlimit-reverse-20261213-160935.
