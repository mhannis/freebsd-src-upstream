# Excluded paced controls and fixed-port repair

The following incomplete matrices are excluded from paired performance claims:

| Directory | Failure |
|---|---|
| pending-traffic-a-forward-20261213-172554 | Trial 2: 198.18.3.21, unable to connect stream: Address already in use |
| pending-traffic-a-reverse-20261213-172731 | Trial 1: 198.18.2.11, same client bind failure |
| pending-traffic-a-forward-20261213-172850 | Trial 2: 198.18.2.13, same failure despite reserving the port block |

Full iperf JSON and stderr are preserved locally. A and the other appliances
remained responsive; the QAT heartbeat failure counter stayed zero. Successful
individual trials inside these incomplete matrices are not paired acceptance.

The first hypothesis was an ephemeral control socket colliding with a fixed
data port. Reserving the data-port block prevents that possible collision, but
did not resolve the observed reuse problem. A subsequent namespace `ss -Htan`
read directly showed prior fixed data sockets in TIME-WAIT, for example
198.18.0.2:62007 to 198.18.2.18:5201 and :62010 to 198.18.3.23:5201.
The harness now waits for every socket in the fixed data-port block to close
before starting the next trial. It does not assume tcp_tw_reuse makes an
explicit bind immediately reusable. The wait is bounded to 90 seconds.

Both temporary sysctls are restricted to the existing isolated Linux namespace;
original values are restored, and host namespace settings are checked unchanged.
The same sixteen TCP tuples are still verified across accepted trials. This
repair changes inter-trial settling time, not the measured traffic duration or
the QAT selector. It is not a driver repair.
# Later validation issue: SPI display ordering

The 173820 reverse matrix finished all four traffic trials but failed its
final ordered SPI-list assertion. A's before/after SPI sets match; listing
order is not identity. Because B's initial snapshot had not yet been saved,
the complete two-peer control cannot be retrospectively established and the
matrix stays excluded. Future runs persist both before snapshots before
traffic and compare (child, reqid, direction) -> SPI mappings. No driver
performance conclusion is taken from this incomplete control.

