"""Decode the captured, allowlisted Gen2 QAT control registers; no device access."""
from pathlib import Path
import json

base = Path(__file__).resolve().parent
rows = []
for host in ('a', 'b', '3400'):
    capture = json.loads((base / f'{host}-registers.json').read_text())
    assert capture['read_only_mapping'] and capture['access_width'] == 4
    assert capture['pci_id'] == ('37c88086' if host == '3400' else '19e28086')
    for bank in capture['banks']:
        r = bank['registers']
        ticks = r['int_col_ctl'] & 0xfffff
        expected_ticks = 10000 * (342500000 // 1000000) // 1000
        checks = {
            'timer_matches_conversion': ticks == expected_ticks,
            'timer_enabled': bool(r['int_col_ctl'] & 0x80000000),
            'response_ring8_interrupt_enabled': r['int_col_en'] == 0x100,
            'ring_pair0_8_arbitration_enabled': r['ring_srv_arb_en'] == 1,
            'tx_config_matches': r['tx_config'] == 10,
            'rx_config_matches': r['rx_config'] == 0x2008,
            'srcsel1_matches_source': r['int_srcsel1'] == 0x44444444,
        }
        assert all(checks.values()), (host, bank['bank'], checks)
        rows.append({
            'host': host, 'bank': bank['bank'], 'checks': checks,
            'timer_ticks': ticks,
            'nominal_timer_ns_from_reported_clock': ticks * 1e9 / 342500000,
            'tx_ring_bytes': 1 << ((r['tx_config'] & 0x1f) + 6),
            'rx_ring_bytes': 1 << ((r['rx_config'] & 0x1f) + 6),
            'srcsel0_source_xor_readback': r['int_srcsel0'] ^ 0x4444444c,
            'srcsel0_disposition': 'unresolved; not classified as a driver defect',
            'head_equals_tail_at_capture': all(r[f'{q}_head'] == r[f'{q}_tail'] for q in ('tx', 'rx')),
        })
result = {'read_only': True, 'performance_test': False, 'banks': rows}
(base / 'decoded-readback.json').write_text(json.dumps(result, indent=2) + '\n')
print(f'Validated timer/ring checks on {len(rows)} banks across 3 physical appliances; SRCSEL0 remains unresolved.')
