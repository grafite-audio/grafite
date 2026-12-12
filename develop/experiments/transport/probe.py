#!/usr/bin/env python3
# GRAFITE - SPDX-License-Identifier: LGPL-3.0-or-later
"""Isolated transport experiment, not a production security test."""
import argparse
import concurrent.futures
import http.client
import json
import math
import socket
import subprocess
import time


def run(executable, count):
    with subprocess.Popen([executable], stdout=subprocess.PIPE,
                          text=True) as proc:
        try:
            line = proc.stdout.readline().strip()
            port = int(line.split()[0].split('=')[1])
            print(line, flush=True)

            def request(body=None):
                start = time.perf_counter()
                conn = http.client.HTTPConnection('127.0.0.1', port, timeout=3)
                try:
                    conn.request('GET' if body is None else 'POST', '/probe', body,
                                 {'Connection': 'close'})
                    resp = conn.getresponse()
                    if resp.status != 200 or json.loads(resp.read()) != {'ok': True}:
                        raise RuntimeError('Unexpected response')
                    return (time.perf_counter() - start) * 1000
                finally:
                    conn.close()

            for _ in range(10):
                request()
            for workers in (1, 4):
                start = time.perf_counter()
                with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
                    values = sorted(pool.map(lambda _: request(b'{}'), range(count)))
                elapsed = time.perf_counter() - start
                p = lambda q: values[math.ceil(q * len(values)) - 1]
                print(f'workers={workers} n={count} req_s={count/elapsed:.1f} '
                      f'p50_ms={p(.50):.3f} p95_ms={p(.95):.3f} '
                      f'p99_ms={p(.99):.3f} max_ms={values[-1]:.3f}')

            # Seven incomplete peers leave one nominal slot for normal work.
            peers = []
            try:
                for _ in range(7):
                    peer = socket.create_connection(('127.0.0.1', port), timeout=2)
                    peers.append(peer)
                    peer.sendall(b'GET /probe HTTP/1.1\r\nHost: 127.0.0.1\r\nX: ')
                time.sleep(.025)
                print(f'with_7_partial_peers_ms={request():.3f}')
                start = time.monotonic()
                peer = peers[0]
                peer.settimeout(.08)
                # Trickle below idle timeout, observe absolute deadline.
                closed = False
                while time.monotonic() - start < 1.5:
                    try:
                        peer.sendall(b'a')
                        if not peer.recv(1):
                            closed = True
                            break
                    except socket.timeout:
                        continue
                    except OSError:
                        closed = True
                        break
                print(f'trickle_closed={closed} elapsed_ms='
                      f'{(time.monotonic()-start)*1000:.1f}')
            finally:
                for peer in peers:
                    peer.close()
            # Reject or close oversized body, then verify listener recovery.
            conn = http.client.HTTPConnection('127.0.0.1', port, timeout=3)
            try:
                conn.request('POST', '/probe', b'x' * 4097, {'Connection': 'close'})
                resp = conn.getresponse()
                if resp.status == 200:
                    raise RuntimeError('Oversized body accepted')
                print(f'oversized_body_status={resp.status}')
            except (http.client.RemoteDisconnected, ConnectionResetError, BrokenPipeError):
                print('oversized_body_closed=True')
            finally:
                conn.close()
            print(f'recovery_ms={request():.3f}')
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('executables', nargs='+')
    parser.add_argument('--count', type=int, default=200)
    args = parser.parse_args()
    if args.count < 1:
        parser.error('count must be positive')
    for exe in args.executables:
        run(exe, args.count)
