# Fixed TCP flow controls — 2026-12-13

## Method correction

Earlier iperf runs used ephemeral TCP source ports. Keeping the same IPsec
SAs does not keep inner TCP tuples or RSS placement constant. The large
queue-scan improvement also has source/lock evidence and return controls,
but precise performance estimates and smaller tuning differences need this
additional control. Prior results are retained with this qualification.

The runner now accepts a fixed client-port base and passes `--cport` to
iperf. The collector verifies each reported local port and records both
endpoint addresses/ports. Two pilot runs and all four queue trials used the
same sixteen tuples. Timestamp-safe TIME_WAIT reuse was temporarily enabled
only in the isolated Linux namespace; its original value of 2 was restored,
and the host namespace stayed at 2. TCP timestamps remained enabled. No
workstation NIC or production network was changed.

## Queue comparison with fixed tuples

Same SAs, binaries, sixteen TCP tuples, 30 seconds per trial, offered 5 Gb/s
in reverse. Only the 3400 IPv4 input queue limit changed 1000/2048/1000/2048.

| Limit | Gb/s | Retransmits | IPv4/ESP queue drops | A p95 ms | B p95 ms |
|---|---:|---:|---:|---:|---:|
| 1000 | 5.000542 | 337 | 0/0 | 1.03 | 1.01 |
| 2048 | 5.000484 | 0 | 0/0 | 0.741 | 0.948 |
| 1000 | 5.000546 | 0 | 0/0 | 1.35 | 1.18 |
| 2048 | 5.000410 | 0 | 0/0 | 0.843 | 1.2 |

All 100 pings per peer returned in every trial. This particular fixed-flow
set had no software queue loss at either size, so it does not justify a
permanent increase. Original limit 1000 was restored. The first trial's 337
retransmissions occurred without software queue drops; do not label all
retransmissions as queue loss. A separate ephemeral-port comparison had
5447/2599/0/0 drops across the same sizes and is insufficient to isolate
queue-size benefit because flow tuples changed between trials.

This does not refute earlier observed router drops or establish that all
possible flow assignments are loss-free. Source: fixed-flow-queue-20261213-155312
and qlimit-reverse-20261213-155350. The separate blocked-scan comparison
also reproduced its improvement with fixed tuples; see FIXED-FLOW-BLOCKED.md.
