# Gen2 QAT hardware control readback — 2026-12-13

## Result

Read actual ETR control registers on both physical Edge 680 appliances
(Atom C3958, C3xxx PF 8086:19e2, FreeBSD 15.1) and the Edge 3400
(Xeon D-2145NT, C62x PF 8086:37c8, pfSense/FreeBSD 16).
Banks 1 and 2 on all three had matching timer, ring configuration,
interrupt-enable and arbitration-enable values. This establishes that the
configured 10,000 ns timer reaches the hardware in this configuration.
It does not establish optimal settings or measure interrupt latency.

| Control, bank-relative offset | Readback on all six banks | Interpretation |
|---|---|---|
| TX ring 0 configuration, 0x000 | 0x0000000a | 64 KiB ring |
| RX ring 8 configuration, 0x020 | 0x00002008 | 16 KiB ring; fixed near-full field 8, near-empty field 0 |
| Interrupt source select 0, 0x174 | 0x44444444 | Differs from inspected source's 0x4444444c; unresolved below |
| Interrupt source select 1, 0x178 | 0x44444444 | Matches inspected source |
| Coalescing interrupt enable, 0x17c | 0x00000100 | Response ring 8 enabled |
| Coalescing control, 0x180 | 0x80000d5c | Enable bit set; 3,420 timer ticks |
| Ring service arbiter enable, 0x19c | 0x00000001 | TX ring 0 / RX ring 8 pair enabled |

Ring sizes are byte capacities, not request limits. The field-8 watermark
constant is named `ADF_RING_NEAR_WATERMARK_512` in source; this report does
not reinterpret that label as an independently verified occupancy unit.
Heads equaled tails at capture. These sequential observations are not an
atomic snapshot or a proof of behavior under traffic.

## Timer conversion

All three report `dev.qat.0.frequency=685000000`. Both device callbacks
return half the AE clock for this conversion: 342,500,000 Hz. The inspected
`adf_get_coalesc_timer()` first truncates the clock to integer MHz:

```
10000 ns * (342500000 / 1000000) / 1000 = 3420 ticks
control = 0x80000000 | 3420 = 0x80000d5c
```

That exactly matches hardware. At the reported clock, 3,420 ticks is
9,985.40 ns, approximately 14.60 ns (0.146%) below the requested interval.
This is a small conversion-rounding effect, not a demonstrated bottleneck.
No timer setting or arithmetic was changed. No modern QATlib timer API was
needed to establish this legacy register path.

## Interrupt-source discrepancy remains open

In `qat_common/adf_transport.c`, `adf_init_bank()` calls
`write_csr_int_srcsel()` for each selector. The Gen2 callback in
`qat_common/adf_gen2_hw_data.c` substitutes `0x4444444c` for index 0.
All six physical bank readbacks instead returned `0x44444444`: XOR 0x8.
Index 1 matches. The source macro maps index 0 to the collected 0x174
offset, so this is not explained by swapping the two selector indexes.

This is an observed source/readback difference, **not an established bug**.
The audit has not established whether bit 3 is readable, writable, ignored
on these generations, changed later, or differs in the exact loaded build.
The common source inventory is not binary attestation of all three loaded
modules. A next targeted investigation must establish the exact programmed
instruction and Intel's bit/readback semantics before proposing a change.
No write, forced readback test, or speculative patch was performed.

## Collection and validation

`qat_csr_readonly.c` is an allowlisted collector, compiled on FreeBSD with:

```
cc -O2 -Wall -Wextra -Werror -static qat_csr_readonly.c -o qat_csr_readonly
```

The same binary hash was verified on all three appliances:
`c9cb7d16a444cdbe135e7c9216fe7d038d8776f2f7eace0ce3027d91b92e0daf`.
A and B compiled it independently; A's static binary also ran on the 3400.
It validates device ID, enabled memory BAR at PCI config offset 0x20 and
256 KiB BAR size. This PCI BAR offset is not the driver's resource-array
index. It maps with `PCIOCBARMMAP`, flags zero and `VM_MEMATTR_DEVICE`.
The inspected FreeBSD PCI ioctl implementation grants read-only mapping
without resource activation for these flags. Opening `/dev/pci` read/write
is required for the mapping ioctl; the mapping itself is read-only.

The collector performs aligned volatile 32-bit reads at fixed offsets,
using the Gen2 0x1000 bank stride. It does not expose arbitrary offsets,
write CSRs, read ring payloads, read interrupt-acknowledgement registers,
or issue firmware commands. It unmaps after collection. Privileged MMIO
inspection is deliberately limited to these identified lab devices; this
is not a claim that arbitrary register reads are harmless.

Post-read checks at 19:40 UTC found all appliances reachable, with QAT
heartbeat reporting 1 and `heartbeat_failed=0`. Owner mode remained 1,
inline processing 0 and native backpressure 0; services remained `sym;dc`.
There was no reboot, module replacement or runtime tuning in this pass.
Heartbeat counters are a point-in-time health check, not a stress test.

`decode_readback.py` validates the captured IDs, widths, timer conversion,
ring encodings and masks across six banks. It preserves the unresolved
SRCSEL0 difference rather than treating it as a passing check. Raw JSON,
decoded results and collector source accompany this report. Kernel virtual
addresses and host access credentials are excluded from the export.

## Source and scope

The versioned source inventory accompanies the preceding hardware-interface
audit. Relevant files under `sys/dev/qat/`: `qat_common/adf_transport.c`,
`qat_common/adf_gen2_hw_data.c`, `include/common/adf_gen2_hw_data.h`,
`include/common/adf_transport_access_macros.h`, and the C3xxx/C62x hardware
clock callbacks. Mapping semantics were checked in `sys/dev/pci/pci_user.c`
and `sys/sys/pciio.h`.

This closes initial timer/ring readback for the two active crypto banks,
not the full hardware capability audit. Engine mappings, DMA publication,
RAS masks, firmware commands and reset lifecycle remain separate items.
AI-assisted development, source inspection and physical lab validation;
no new upstream submission, DCO sign-off or performance claim.
