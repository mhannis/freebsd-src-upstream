# Physical QAT interrupt moderation and CPU placement

Read-only inspection, 2026-12-13. Two Dell Edge 680 appliances (Atom C3958,
C3xxx QAT, FreeBSD 15.1) and one Edge 3400 (Xeon D-2145NT, C62x QAT,
pfSense/FreeBSD 16). The experimental exclusive-owner QAT wrapper remains
loaded with inline submission disabled. No affinity, timer, module, or
network settings were changed by this inspection.

## Hardware and live exposure

| Appliance | Active crypto banks | Configured coalescing | Bank IRQs at capture | Allowed CPUs |
|---|---|---|---|---|
| Edge 680 A | 1, 2 | Enabled; 10,000 ns (10 us) | 147, 148 | 0-15 |
| Edge 680 B | 1, 2 | Enabled; 10,000 ns (10 us) | 146, 147 | 0-15 |
| Edge 3400 | 1, 2 | Enabled; 10,000 ns (10 us) | 183, 184 | 0-15 |

Both instances are in interrupt mode (`Cy0IsPolled = Cy1IsPolled = 0`).
Their generated configuration lists `Cy0CoreAffinity = 0` and
`Cy1CoreAffinity = 1`, but the actual IRQ and interrupt-thread affinity masks
allow all 16 CPUs. The two experimental `qat_pending` worker threads also
allow all 16 CPUs on each appliance. A configured instance core is therefore
not proof of IRQ or pending-worker pinning.

`BankNCoreAffinity = 255` is the driver's intentional
`ADF_CFG_AFFINITY_WHATEVER` sentinel, not a claim that CPU 255 exists.
The generated bank response-count setting is zero; its presence in the
configuration is not proof of an independently active count threshold.

The timer values above are configuration readback, **not a hardware CSR
readback**. This inspection did not map PCI BARs or read/write device MMIO.

## What can be adjusted now

* CPU placement: FreeBSD `cpuset` exposes live interrupt affinity (`-x IRQ`)
  and thread affinity (`-t TID`). Queries of both kinds succeeded on all
  three appliances. This does not require modifying OpenCrypto or compiling
  a new QAT driver. IRQ/TID numbers must be rediscovered after reload/boot.
* Hardware moderation: supported by QAT and present in initialization
  configuration, but no writable per-bank timer/affinity sysctl was exposed
  by these installed stacks. `dev.qat.0.dev_cfg` and transport bank debug
  nodes are read-only. The bank debug output shows ring state, not the
  programmed coalescing timer register. `adf_ctl` was not on PATH.
* Existing writable device controls include state, service/mode selection,
  and user-process count; they do not provide a live timer setter. A timer
  experiment needs validated initialization plumbing or a narrow driver
  control with register readback and appropriate bounds/synchronization.

The official [FreeBSD cpuset manual](https://man.freebsd.org/cgi/man.cgi?query=cpuset&sektion=1&format=html)
documents interrupt and thread targets. The current inspection queried
masks only; it did not exercise the setters.

## Placement interpretation

Sampled/last IRQ-thread CPUs were A: 0/1, B: 15/0, and 3400: 6/8 for banks
1/2 respectively. `ps` reports the running CPU or last CPU; these samples
are not affinity restrictions, proof of load balancing, or a performance
measurement. The initial collection used unsupported `ps` field `cpuid`;
it was corrected to `cpu` and the initial output was not used for placement.

The 3400 topology explicitly labels adjacent pairs 0/1, 2/3, ..., 14/15 as
SMT siblings. On the 680s the adjacent pairs share L2 but are not labeled
SMT. Do not assume the same logical-CPU pairing means the same physical-core
relationship on the two CPU families.

## Source trace

Inspected local FreeBSD 1600028 QAT source under `sys/dev/qat/`:

* `include/common/adf_cfg_common.h`: affinity sentinel definition.
* `qat_common/adf_cfg_section.c`, `adf_cfg_create_accel_section`: generated
  per-bank timer and affinity configuration; bank affinity uses the sentinel.
* `qat_common/adf_isr.c`: threaded `bus_setup_intr` and `bus_bind_intr` path.
* `qat_common/adf_transport.c`, `adf_get_coalesc_timer`: timer retrieval,
  clock-dependent conversion, bounds, and initialization path. A disabled
  moderation setting uses a minimum timer in the combined register path;
  do not equate it with writing an unvalidated literal zero.
* `qat_common/adf_cfg_sysctl.c`: writable state/service/mode controls.
* `qat_common/adf_freebsd_cfg_dev_dbg.c` and
  `qat_common/adf_freebsd_transport_debug.c`: read-only debug interfaces.

The runtime OID and affinity queries were performed independently on all
three hosts; source tracing does not substitute for their live state.

## Next experiment and limitations

Explicit CPU placement is the immediately available single-variable test:
compare the existing scheduler placement with selected IRQ/worker placement,
keeping binaries, coalescing, sessions, and traffic fixed. Choose physical
cores using each machine's topology, measure both directions, and return to
baseline. Reduced handoff/cache costs are a hypothesis, not an established
gain. Hardware moderation is a separate variable and should be tested only
after adding verified control/readback.

No performance result or new driver defect is established here. The 3400
also showed repeated QAT taskqueue thread names after earlier reload work;
that is an incidental lifecycle observation requiring separate provenance
before it can be classified as a leak.

The accompanying sanitized JSON contains selected configuration values,
CPU masks, and IRQ/thread samples. Full command captures remain local.
This report was prepared with AI assistance from physical hardware reads;
it is a research record, not an upstream submission or human DCO sign-off.
