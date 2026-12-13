"""Isolated VM traffic generator with optional TCP MSS for packet-rate tests."""

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import hashlib
import subprocess


def run_one(address, streams, seconds, mss, reverse, bitrate=0, zerocopy=False,
            binary='/home/tester/qat-tools/iperf-3.22.1/bin/iperf3',client_port=0):
    command = ['ip', 'netns', 'exec', 'edge3400', binary, '-c', address,
               '-B', '198.18.0.2', '-p', '5201', '-P', str(streams),
               '-t', str(seconds), '-J']
    if mss:
        command += ['-M', str(mss)]
    if reverse:
        command.append('-R')
    if bitrate:
        command += ['-b', str(bitrate)]
    if zerocopy:
        command += ['-Z']
    if client_port:
        command += ['--cport', str(client_port)]
    result = subprocess.run(command, capture_output=True, text=True,
                            timeout=seconds + 20)
    try:
        data = json.loads(result.stdout)
    except json.JSONDecodeError:
        return address, {'error': 'invalid iperf JSON',
                         'returncode': result.returncode,
                         'stderr_tail': result.stderr[-500:],
                         'stdout_tail': result.stdout[-500:]}
    if result.returncode:
        # With -J, iperf commonly reports failures on stdout, not stderr.
        # Preserve its JSON error instead of replacing it with an empty string.
        data.setdefault('error', result.stderr[-500:] or
                        'iperf exited with status '+str(result.returncode))
        data['returncode'] = result.returncode
        data['stderr_tail'] = result.stderr[-500:]
    return address, data


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--addresses', required=True)
    parser.add_argument('--streams', type=int, required=True)
    parser.add_argument('--seconds', type=int, required=True)
    parser.add_argument('--mss', type=int, default=0)
    parser.add_argument('--reverse', action='store_true')
    parser.add_argument('--bitrate-per-flow', type=int, default=0)
    parser.add_argument('--zerocopy', action='store_true')
    parser.add_argument('--client-port-base',type=int,default=0)
    parser.add_argument('--iperf-binary',default='/home/tester/qat-tools/iperf-3.22.1/bin/iperf3',
                        choices=('/usr/bin/iperf3','/home/tester/qat-tools/iperf-3.22.1/bin/iperf3'))
    args = parser.parse_args()
    if args.bitrate_per_flow < 0:
        parser.error('bitrate must be nonnegative')
    addresses = args.addresses.split(',')
    if args.client_port_base and (args.streams != 1 or not 1024 <= args.client_port_base <= 65535-len(addresses)):
        parser.error('fixed ports require one stream and a valid nonprivileged port range')
    with open(args.iperf_binary,'rb') as f:
        binary_hash=hashlib.sha256(f.read()).hexdigest()
    version=subprocess.run([args.iperf_binary,'--version'],capture_output=True,text=True,check=True).stdout
    monitor = subprocess.Popen(['mpstat', '-P', 'ALL', '1', str(args.seconds + 3)],
                               stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True)
    results = {}
    with ThreadPoolExecutor(max_workers=len(addresses)) as pool:
        futures = [pool.submit(run_one, address, args.streams, args.seconds,
                               args.mss, args.reverse, args.bitrate_per_flow,
                               args.zerocopy,args.iperf_binary,
                               args.client_port_base+index if args.client_port_base else 0)
                   for index,address in enumerate(addresses)]
        for future in as_completed(futures):
            address, result = future.result()
            results[address] = result
    cpu, _ = monitor.communicate(timeout=args.seconds + 10)
    print(json.dumps({'results': results, 'peer_cpu': cpu,
                      'client_identity':{'path':args.iperf_binary,'sha256':binary_hash,'version':version}}))


if __name__ == '__main__':
    main()
