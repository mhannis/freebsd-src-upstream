# FreeBSD 15.1 C3xxx QAT candidate

These three patches apply to the official FreeBSD 15.1-RELEASE `src.txz` tree.
The first two are the same C3xxx source changes built for FreeBSD 16; the
third adds their per-device arbiter-map field to the FreeBSD 15.1 shared
structure. Apply all three in numerical order.

The four tied modules in `../../qat-build/edge680-freebsd15-candidate.tar`
were compiled on a FreeBSD 15.1-RELEASE VM with the matching release source.
All four loaded there without QAT hardware. They have not been tested on an
Edge 680. This candidate does not contain the separate FreeBSD 16 common
correctness and audit changes.

Source changes: preserve PCIe path maximum payload instead of forcing 256
bytes on C3xxx; keep each C3xxx accelerator's arbiter mapping in its own
hardware-data allocation. These are general correctness changes, not a
demonstrated fix for a 680 crash or a throughput improvement.
