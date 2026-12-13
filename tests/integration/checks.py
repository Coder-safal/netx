#!/usr/bin/env python3
"""Offline command tests: local DNS, HTTP, TLS, sockets, and helper fixtures."""
import http.server
import json
import os
from pathlib import Path
import shutil
import socket
import socketserver
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest

BINARY = str(Path(sys.argv.pop(1)).resolve())


class Handler(http.server.BaseHTTPRequestHandler):
    # HTTP/1.1 with Content-Length delimits every body. An HTTP/1.0 response ended only by closing the TLS
    # socket without close_notify is rejected by OpenSSL 3 with libcurl 7.81 (Ubuntu 22.04) as a truncation.
    protocol_version = 'HTTP/1.1'
    plain_port = 0  # the plaintext fixture port, for HTTPS -> HTTP downgrade redirects

    def log_message(self, *_):
        pass

    def redirect(self, location, code=302):
        self.send_response(code)
        if location is not None:
            self.send_header('Location', location)
        self.send_header('Content-Length', '0')
        self.end_headers()

    def do_GET(self):
        path = self.path
        if path == '/slow':
            time.sleep(1.5)
        local = f'127.0.0.1:{self.server.server_address[1]}'
        redirects = {
            '/redirect': '/ok', '/loop-a': '/loop-b', '/loop-b': '/loop-a',
            '/absolute': f'http://{local}/ok' if not isinstance(self.connection, ssl.SSLSocket) else f'https://{local}/ok',
            '/downgrade': f'http://127.0.0.1:{Handler.plain_port}/ok',
            '/credentials': f'http://user:secret@{local}/ok', '/ftp': f'ftp://{local}/file',
        }
        if path in redirects:
            return self.redirect(redirects[path])
        if path.startswith('/code/'):
            return self.redirect('/ok', int(path.rsplit('/', 1)[1]))
        if path == '/no-location':
            return self.redirect(None)
        if path == '/big-header':
            self.send_response(200)
            for index in range(80):
                self.send_header(f'X-Fill-{index}', 'y' * 1000)
            self.send_header('Content-Length', '0')
            self.end_headers()
            return
        status = 200
        if path == '/missing':
            status = 404
        elif path.startswith('/status/'):
            status = int(path.rsplit('/', 1)[1])
        body = b'' if status == 204 else b'x' * (4096 if path == '/large' else 2)
        self.send_response(status)
        if status != 204:
            self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
            pass


class DNS(socketserver.BaseRequestHandler):
    def handle(self):
        query, connection = self.request
        offset = 12
        labels = []
        while query[offset]:
            length = query[offset]
            labels.append(query[offset + 1:offset + 1 + length].decode('ascii'))
            offset += 1 + length
        name = '.'.join(labels)
        end = offset + 5
        kind = struct.unpack('!H', query[offset + 1:offset + 3])[0]
        if name == 'timeout.test':
            return
        rcode = {'missing.test': 3, 'servfail.test': 2, 'refused.test': 5}.get(name, 0)
        if kind == 12 and not name.endswith('.arpa'):
            rcode = 3
        records = {
            1: socket.inet_aton('192.0.2.1'),
            28: socket.inet_pton(socket.AF_INET6, '2001:db8::1'),
            5: b'\x05alias\x04test\x00',
            2: b'\x02ns\x04test\x00',
            15: b'\x00\x00\x00' if name == 'nullmx.test' else b'\x00\x0a\x04mail\x04test\x00',
            16: b'\x0aevil\x1b[2Jok' if name == 'evil.test' else b'\x05hello\x05world',
            6: b'\x02ns\x04test\x00\x04host\x04test\x00' + struct.pack('!IIIII', 1, 2, 3, 4, 5),
            257: b'\x00\x05issueissuer.test',
            12: b'\x04host\x04test\x00',
        }
        payload = records.get(kind, b'')
        if name == 'malformed.test':
            payload = b'\x01\x02\x03'  # an A record must be four bytes
        count = 0 if rcode or name == 'empty.test' else 1
        response = query[:2] + struct.pack('!HHHHH', 0x8180 | rcode, 1, count, 0, 0) + query[12:end]
        if count:
            response += b'\xc0\x0c' + struct.pack('!HHIH', kind, 1, 120, len(payload)) + payload
        connection.sendto(response, self.client_address)


STATUSES = {'PASS', 'WARN', 'FAIL', 'SKIPPED'}


def validate_schema(test, report):
    """Strict structural check equivalent to docs/json-schema-1.json, without third-party modules."""
    test.assertEqual(set(report), {'schema_version', 'exit_code', 'results'})
    test.assertEqual(report['schema_version'], 1)
    test.assertIn(report['exit_code'], (0, 1, 3))
    test.assertIsInstance(report['results'], list)
    for result in report['results']:
        test.assertEqual(set(result), {'check', 'status', 'summary', 'elapsed_ms', 'details', 'hints'})
        test.assertIsInstance(result['check'], str)
        test.assertIn(result['status'], STATUSES)
        test.assertIsInstance(result['summary'], str)
        test.assertIsInstance(result['elapsed_ms'], (int, float))
        test.assertNotIsInstance(result['elapsed_ms'], bool)
        test.assertGreaterEqual(result['elapsed_ms'], 0)
        test.assertIsInstance(result['details'], dict)
        for key, value in result['details'].items():
            test.assertIsInstance(key, str)
            test.assertIsInstance(value, str)
        test.assertIsInstance(result['hints'], list)
        for hint in result['hints']:
            test.assertIsInstance(hint, str)
    statuses = [result['status'] for result in report['results']]
    if 'FAIL' in statuses:
        test.assertEqual(report['exit_code'], 1)


class IPv6Server(http.server.ThreadingHTTPServer):
    address_family = socket.AF_INET6


class Checks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.directory = Path(cls.temp.name)
        cls.http = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        cls.dns = socketserver.ThreadingUDPServer(('127.0.0.1', 0), DNS)
        cls.servers = [cls.http, cls.dns]
        for server in cls.servers:
            threading.Thread(target=server.serve_forever, daemon=True).start()
        cls.url = f'http://127.0.0.1:{cls.http.server_port}'
        Handler.plain_port = cls.http.server_port
        try:
            cls.http6 = IPv6Server(('::1', 0), Handler)
            cls.servers.append(cls.http6)
            threading.Thread(target=cls.http6.serve_forever, daemon=True).start()
        except OSError:
            cls.http6 = None
        cls.secure6 = None
        cls.dns_address = f'127.0.0.1:{cls.dns.server_address[1]}'
        cls.openssl = shutil.which('openssl')
        cls.secure = []
        if cls.openssl:
            for label, days, san in [('valid', 365, 'IP:127.0.0.1,IP:::1,DNS:localhost'),
                                     ('soon', 2, 'IP:127.0.0.1,DNS:localhost'),
                                     ('wrong', 365, 'DNS:wrong.test')]:
                cert, key = cls.directory / f'{label}.pem', cls.directory / f'{label}.key'
                subprocess.run([cls.openssl, 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                                '-keyout', str(key), '-out', str(cert), '-days', str(days),
                                '-subj', '/CN=localhost', '-addext', f'subjectAltName={san}'],
                               check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                context.load_cert_chain(cert, key)
                server.socket = context.wrap_socket(server.socket, server_side=True)
                cls.servers.append(server)
                threading.Thread(target=server.serve_forever, daemon=True).start()
                cls.secure.append((f'https://127.0.0.1:{server.server_port}', str(cert)))
            # Issue an explicitly expired leaf under the trusted local fixture CA.
            (cls.directory / 'index').write_text('')
            (cls.directory / 'serial').write_text('1000\n')
            config = cls.directory / 'ca.conf'
            config.write_text(f'''[ca]
default_ca=fixture
[fixture]
database={cls.directory}/index
serial={cls.directory}/serial
new_certs_dir={cls.directory}
certificate={cls.directory}/valid.pem
private_key={cls.directory}/valid.key
default_md=sha256
policy=policy
[policy]
commonName=supplied
[leaf]
subjectAltName=IP:127.0.0.1,DNS:localhost
''')
            subprocess.run([cls.openssl, 'req', '-new', '-key', str(cls.directory / 'valid.key'),
                            '-subj', '/CN=expired.localhost', '-out', str(cls.directory / 'expired.csr')],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run([cls.openssl, 'ca', '-batch', '-config', str(config), '-extensions', 'leaf',
                            '-in', str(cls.directory / 'expired.csr'), '-out', str(cls.directory / 'expired.pem'),
                            '-startdate', '20200101000000Z', '-enddate', '20210101000000Z'],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(cls.directory / 'expired.pem', cls.directory / 'valid.key')
            server.socket = context.wrap_socket(server.socket, server_side=True)
            cls.servers.append(server)
            threading.Thread(target=server.serve_forever, daemon=True).start()
            cls.secure.append((f'https://127.0.0.1:{server.server_port}', str(cls.directory / 'valid.pem')))
            # A leaf that only becomes valid in the future.
            subprocess.run([cls.openssl, 'req', '-new', '-key', str(cls.directory / 'valid.key'),
                            '-subj', '/CN=future.localhost', '-out', str(cls.directory / 'future.csr')],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run([cls.openssl, 'ca', '-batch', '-config', str(config), '-extensions', 'leaf',
                            '-in', str(cls.directory / 'future.csr'), '-out', str(cls.directory / 'future.pem'),
                            '-startdate', '20990101000000Z', '-enddate', '21000101000000Z'],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(cls.directory / 'future.pem', cls.directory / 'valid.key')
            server.socket = context.wrap_socket(server.socket, server_side=True)
            cls.servers.append(server)
            threading.Thread(target=server.serve_forever, daemon=True).start()
            cls.secure.append((f'https://127.0.0.1:{server.server_port}', str(cls.directory / 'valid.pem')))
            if cls.http6:
                cert, key = cls.directory / 'valid.pem', cls.directory / 'valid.key'
                server = IPv6Server(('::1', 0), Handler)
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                context.load_cert_chain(cert, key)
                server.socket = context.wrap_socket(server.socket, server_side=True)
                cls.servers.append(server)
                threading.Thread(target=server.serve_forever, daemon=True).start()
                cls.secure6 = (f'https://[::1]:{server.server_port}', str(cert))

    @classmethod
    def tearDownClass(cls):
        for server in cls.servers:
            server.shutdown()
            server.server_close()
        cls.temp.cleanup()

    def run_netx(self, *args, expected=0, env=None):
        result = subprocess.run([BINARY, *map(str, args)], capture_output=True, text=True, timeout=20, env=env)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def report(self, *args, expected=0, env=None):
        result = self.run_netx(*args, '--json', expected=expected, env=env)
        report = json.loads(result.stdout)
        validate_schema(self, report)
        self.assertEqual(report['exit_code'], expected)
        self.assertEqual(result.stderr, '')
        return report['results']

    def test_help_and_validation(self):
        for command in ['dns', 'http', 'tls', 'diagnose', 'check', 'tcp', 'ports', 'ping', 'trace']:
            with self.subTest(command=command):
                self.assertIn('Usage: netx', self.run_netx(command, '--help').stdout)
                self.run_netx(command, '--unknown', expected=2)
                if command != 'ports':
                    self.run_netx(command, expected=2)
        for args in [('http', 'file:///etc/passwd'), ('http', self.url, '--timeout', '0'),
                     ('tcp', 'localhost', '--ports', '80,'), ('tcp', 'localhost', '--ports', '65536'),
                     ('ping', 'localhost', '--count', '0'), ('trace', 'localhost', '--max-hops', '0'),
                     ('ports', '--port', '0'), ('http', self.url, '-4', '-6')]:
            self.run_netx(*args, expected=2)

    def test_dns_all_types(self):
        expected = {'A': '192.0.2.1', 'AAAA': '2001:db8::1', 'CNAME': 'alias.test',
                    'MX': '10 mail.test', 'NS': 'ns.test', 'TXT': '"hello" "world"',
                    'SOA': 'ns.test host.test 1 2 3 4 5', 'CAA': '0 issue "issuer.test"', 'PTR': 'host.test'}
        for kind, answer in expected.items():
            with self.subTest(kind=kind):
                host = '192.0.2.1' if kind == 'PTR' else 'fixture.test'
                report = self.report('dns', host, '--type', kind, '--server', self.dns_address)[0]
                self.assertEqual(report['details']['record_1'], answer + '  TTL 120s')
        report = self.report('dns', 'nullmx.test', '--type', 'MX', '--server', self.dns_address)[0]
        self.assertEqual(report['details']['record_1'], '0 .  TTL 120s')
        report = self.report('dns', '_dmarc.fixture.test', '--type', 'TXT', '--server', self.dns_address)[0]
        self.assertEqual(report['details']['record_1'], '"hello" "world"  TTL 120s')
        reports = self.report('dns', 'fixture.test', '--compare', self.dns_address + ',' + self.dns_address)
        self.assertEqual(len(reports), 2)
        self.report('dns', '2001:db8::1', '--type', 'PTR', '--server', self.dns_address)

    def test_dns_errors(self):
        for name, reason in [('missing.test', 'NXDOMAIN'), ('servfail.test', 'SERVFAIL'),
                             ('empty.test', 'No records'), ('timeout.test', 'timeout')]:
            with self.subTest(name=name):
                result = self.report('dns', name, '--server', self.dns_address, '--timeout', '1', expected=1)[0]
                self.assertIn(reason, result['summary'])

    def test_http_status_redirects_and_limits(self):
        report = self.report('http', self.url + '/ok')[0]
        self.assertEqual(report['details']['status'], '200')
        for key in ['dns', 'connect', 'tls', 'first_byte', 'total']:
            self.assertIn(key, report['details'])
        report = self.report('http', self.url + '/redirect')[0]
        self.assertIn('302', report['details']['redirect_chain'])
        self.assertIn('200', report['details']['redirect_chain'])
        self.report('http', self.url + '/missing', expected=1)
        for path, options, reason in [('/loop-a', [], 'loop'),
                                      ('/redirect', ['--max-redirects', '0'], 'limit'),
                                      ('/large', ['--max-body', '8'], 'body'),
                                      ('/slow', ['--timeout', '1'], 'timed out')]:
            report = self.report('http', self.url + path, *options, expected=1)[0]
            self.assertIn(reason, report['summary'].lower())

    def test_tcp_and_ports(self):
        port = self.http.server_port
        report = self.report('tcp', '127.0.0.1', '--ports', str(port), '-4')[0]
        self.assertNotIn('first_byte', report['details'])
        report = self.report('ports', '--port', str(port))[0]
        self.assertTrue(any(f':{port} ' in value for value in report['details'].values()))
        with socket.create_connection(('127.0.0.1', port)):
            report = self.report('ports', '--port', str(port), '--established')[0]
            self.assertTrue(any('ESTABLISHED' in value for value in report['details'].values()))
        with socket.socket() as reserved:
            reserved.bind(('127.0.0.1', 0))
            self.report('tcp', '127.0.0.1', '--ports', str(reserved.getsockname()[1]), '-4', expected=1)

    def test_tcp_ipv6(self):
        try:
            server = socket.socket(socket.AF_INET6, socket.SOCK_STREAM)
            server.bind(('::1', 0))
            server.listen()
        except OSError as error:
            self.skipTest(f'IPv6 unavailable: {error}')
        try:
            self.report('tcp', '[::1]', '--ports', str(server.getsockname()[1]), '-6')
        finally:
            server.close()

    def test_tls(self):
        if not self.openssl:
            self.skipTest('openssl fixture generator not installed')
        url, ca = self.secure[0]
        report = self.report('tls', url, '--ca-file', ca, '--chain')[0]
        self.assertEqual(report['details']['hostname_match'], 'PASS')
        self.assertEqual(report['details']['trust_chain'], 'PASS')
        self.assertGreater(int(report['details']['days_left']), 300)
        self.assertIn('chain_0_Cert', report['details'])
        self.report('tls', url, expected=1)
        self.report('http', url, '--ca-file', ca)
        url, ca = self.secure[1]
        self.assertIn('expires', self.report('tls', url, '--ca-file', ca, expected=3)[0]['summary'])
        url, ca = self.secure[2]
        self.report('tls', url, '--ca-file', ca, expected=1)
        url, ca = self.secure[3]
        report = self.report('tls', url, '--ca-file', ca, expected=1)[0]
        self.assertIn('expired', report['summary'])

    def test_diagnose_dependencies(self):
        # TLS cannot apply to plain HTTP, so its SKIPPED step must not turn a healthy endpoint into exit 3.
        report = self.report('diagnose', self.url)
        self.assertEqual([step['check'] for step in report], ['DNS', 'TCP', 'TLS', 'HTTP', 'CONCLUSION'])
        self.assertEqual(report[2]['status'], 'SKIPPED')
        self.assertEqual(report[4]['status'], 'PASS')
        self.assertEqual(self.run_netx('check', self.url).returncode, 0)
        with socket.socket() as reserved:
            reserved.bind(('127.0.0.1', 0))
            report = self.report('diagnose', f'https://127.0.0.1:{reserved.getsockname()[1]}', expected=1)
        self.assertEqual(report[1]['status'], 'FAIL')
        self.assertEqual(report[2]['status'], 'SKIPPED')
        self.assertEqual(report[3]['status'], 'SKIPPED')
        if self.openssl:
            url, ca = self.secure[0]
            self.report('diagnose', url, '--ca-file', ca)
            self.assertIn('CONCLUSION', self.run_netx('check', url, '--ca-file', ca).stdout)
            report = self.report('diagnose', url, expected=1)
            self.assertEqual(report[2]['status'], 'FAIL')
            self.assertEqual(report[3]['status'], 'SKIPPED')

    def test_ping_fallback_and_trace_helpers(self):
        helper = self.directory / 'helpers'
        helper.mkdir(exist_ok=True)
        ping = helper / 'ping'
        ping.write_text("#!/bin/sh\necho 'ping: socket: Operation not permitted'\nexit 2\n")
        ping.chmod(0o755)
        env = {**os.environ, 'PATH': str(helper)}
        report = self.report('ping', '127.0.0.1', '--port', self.http.server_port, '--count', '1', expected=3, env=env)[0]
        self.assertIn('TCP fallback', report['details']['method'])
        self.assertIn('jitter_stddev_ms', report['details'])
        report = self.report('trace', '127.0.0.1', expected=3, env=env)[0]
        self.assertEqual(report['status'], 'SKIPPED')
        trace = helper / 'traceroute'
        trace.write_text("#!/bin/sh\necho '1 127.0.0.1 0.1 ms'\n")
        trace.chmod(0o755)
        self.report('trace', '127.0.0.1', env=env)
        trace.write_text("#!/bin/sh\necho '1 192.0.2.1 0.1 ms'\n")
        self.assertEqual(self.report('trace', '127.0.0.1', expected=3, env=env)[0]['status'], 'WARN')
        ping.write_text("#!/bin/sh\necho '1 packets transmitted, 1 received, 0% packet loss'\necho 'rtt min/avg/max/mdev = 0.1/0.2/0.3/0.1 ms'\n")
        report = self.report('ping', '127.0.0.1', '--count', '1', env=env)[0]
        self.assertEqual(report['details']['latency_mean_ms'], '0.2')
        self.assertEqual(report['details']['packet_loss'], '0%')


    def helpers(self, **scripts):
        """A PATH holding only the given shell-script helpers."""
        helper = Path(tempfile.mkdtemp(dir=self.directory))
        for name, body in scripts.items():
            path = helper / name
            path.write_text('#!/bin/sh\n' + body)
            path.chmod(0o755)
        return {**os.environ, 'PATH': str(helper)}, helper

    def closed_port(self):
        with socket.socket() as reserved:
            reserved.bind(('127.0.0.1', 0))
            return reserved.getsockname()[1]

    def test_help_anywhere_and_usage_errors(self):
        for command, target in [('dns', 'fixture.test'), ('http', self.url), ('tls', 'localhost'),
                                ('diagnose', self.url), ('check', self.url), ('tcp', 'localhost'),
                                ('ping', 'localhost'), ('trace', 'localhost')]:
            with self.subTest(command=command):
                result = self.run_netx(command, target, '--help')
                self.assertIn('Usage: netx', result.stdout)
                self.assertEqual(result.stderr, '')
                self.assertIn('Usage: netx', self.run_netx(command, target, '-h').stdout)
        for args in [('dns', ''), ('http', self.url, '--timeout', ''), ('http', self.url, '--timeout=3'),
                     ('dns', 'https://example.com/'), ('dns', 'bad..name'), ('http', 'http://' + 'a' * 300),
                     ('tls', 'http://localhost'), ('tls', 'HTTP://localhost'), ('tcp', '127.0.0.1', '-6'),
                     ('tcp', '[::1]', '-4'), ('tls', 'localhost', '--ca-file', str(self.directory / 'absent.pem')),
                     ('tls', 'localhost', '--ca-file', str(self.directory)), ('http', self.url, 'extra'),
                     ('dns', 'fixture.test', '--type', 'BOGUS')]:
            with self.subTest(args=args):
                result = self.run_netx(*args, expected=2)
                self.assertEqual(result.stdout, '')
                self.assertIn('--help', result.stderr)

    def test_dns_error_types(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as closed:
            closed.bind(('127.0.0.1', 0))
            unused = f'127.0.0.1:{closed.getsockname()[1]}'
        for name, server, error_type in [('missing.test', self.dns_address, 'nxdomain'),
                                         ('servfail.test', self.dns_address, 'servfail'),
                                         ('refused.test', self.dns_address, 'refused'),
                                         ('empty.test', self.dns_address, 'no_records'),
                                         ('timeout.test', self.dns_address, 'timeout'),
                                         ('malformed.test', self.dns_address, 'malformed'),
                                         ('fixture.test', unused, 'unavailable')]:
            with self.subTest(name=name):
                result = self.report('dns', name, '--server', server, '--timeout', '1', expected=1)[0]
                self.assertEqual(result['status'], 'FAIL')
                self.assertEqual(result['details']['error_type'], error_type)
        result = self.run_netx('dns', 'missing.test', '--server', self.dns_address, expected=1)
        # Text-mode DNS failures are written to stderr (CLI_SPEC.md).
        self.assertEqual(result.stdout, '')
        self.assertIn('NXDOMAIN', result.stderr)
        self.assertIn('error_type: nxdomain', result.stderr)

    def test_hostile_records_are_escaped(self):
        text = self.run_netx('dns', 'evil.test', '--type', 'TXT', '--server', self.dns_address).stdout
        self.assertNotIn('\x1b', text)
        self.assertIn('\\x1b[2J', text)
        report = self.report('dns', 'evil.test', '--type', 'TXT', '--server', self.dns_address)[0]
        self.assertIn('\x1b', report['details']['record_1'])  # JSON keeps the exact bytes, escaped by the encoder

    def test_http_statuses_and_redirect_kinds(self):
        self.report('http', self.url + '/status/500', expected=1)
        self.report('http', self.url + '/status/204')
        for code in [301, 303, 307, 308]:
            with self.subTest(code=code):
                chain = self.report('http', f'{self.url}/code/{code}')[0]['details']['redirect_chain']
                self.assertIn(str(code), chain)
        self.report('http', self.url + '/absolute')
        self.assertEqual(self.report('http', self.url + '/no-location')[0]['details']['status'], '302')
        for path in ['/credentials', '/ftp']:
            with self.subTest(path=path):
                self.report('http', self.url + path, expected=1)
        result = self.report('http', self.url + '/big-header', expected=1)[0]
        self.assertIn('headers', result['summary'].lower())
        self.report('http', f'http://127.0.0.1:{self.closed_port()}/', expected=1)

    def test_http_ignores_proxy_environment(self):
        env = {**os.environ, 'http_proxy': 'http://127.0.0.1:1', 'https_proxy': 'http://127.0.0.1:1',
               'HTTPS_PROXY': 'http://127.0.0.1:1', 'ALL_PROXY': 'http://127.0.0.1:1'}
        self.report('http', self.url + '/ok', env=env)

    def test_https_downgrade_is_a_warning(self):
        if not self.openssl:
            self.skipTest('openssl fixture generator not installed')
        url, ca = self.secure[0]
        result = self.report('http', url + '/downgrade', '--ca-file', ca, expected=3)[0]
        self.assertEqual(result['status'], 'WARN')
        self.assertIn('->', result['details']['downgrade'])
        self.assertTrue(result['hints'])
        report = self.report('diagnose', url + '/downgrade', '--ca-file', ca, expected=3)
        self.assertEqual(report[-1]['status'], 'WARN')
        self.report('http', url + '/absolute', '--ca-file', ca)

    def test_ipv6_http_and_tls(self):
        if not self.http6:
            self.skipTest('IPv6 loopback unavailable')
        port = self.http6.server_address[1]
        self.report('http', f'http://[::1]:{port}/ok', '-6')
        self.report('diagnose', f'http://[::1]:{port}/ok')
        if self.secure6:
            url, ca = self.secure6
            self.assertEqual(self.report('tls', url, '--ca-file', ca)[0]['details']['hostname_match'], 'PASS')

    def test_tls_failure_modes(self):
        if not self.openssl:
            self.skipTest('openssl fixture generator not installed')
        url, ca = self.secure[4]
        self.assertEqual(self.report('tls', url, '--ca-file', ca, expected=1)[0]['status'], 'FAIL')
        self.report('tls', f'https://127.0.0.1:{self.http.server_port}', expected=1)
        self.report('tls', f'127.0.0.1:{self.closed_port()}', expected=1)
        unreadable = self.directory / 'unreadable.pem'
        unreadable.write_text('')
        unreadable.chmod(0)
        if os.geteuid() != 0:  # root can read any file
            self.run_netx('tls', url, '--ca-file', str(unreadable), expected=2)
        garbage = self.directory / 'garbage.pem'
        garbage.write_text('not a certificate\n')
        self.report('tls', self.secure[0][0], '--ca-file', str(garbage), expected=1)

    def test_tcp_failures(self):
        port = self.http.server_port
        results = self.report('tcp', '127.0.0.1', '--ports', f'{port},{self.closed_port()}', '-4', expected=1)
        self.assertEqual([result['status'] for result in results], ['PASS', 'FAIL'])
        results = self.report('tcp', 'nonexistent.invalid', '--ports', '80', '--timeout', '2', expected=1)
        self.assertTrue(results)
        self.assertTrue(all(result['status'] == 'FAIL' for result in results))

    def test_diagnose_family_and_check_text(self):
        self.report('diagnose', self.url, '-4')
        lines = [line for line in self.run_netx('check', self.url).stdout.splitlines() if line.strip()]
        self.assertEqual(len(lines), 5, lines)
        for line, step in zip(lines, ['DNS', 'TCP', 'TLS', 'HTTP', 'CONCLUSION']):
            self.assertIn(step, line)

    def test_ports_family_filter(self):
        port = self.http.server_port
        if os.path.exists('/proc/net/tcp6'):
            for row in self.report('ports', '-6')[0]['details'].values():
                self.assertTrue(row.startswith(('tcp6', 'udp6')), row)
        else:  # IPv6 disabled in this kernel or sandbox: no table to read is SKIPPED, exit 3
            self.assertEqual(self.report('ports', '-6', expected=3)[0]['status'], 'SKIPPED')
        self.assertTrue(any(f':{port} ' in row for row in self.report('ports', '-4')[0]['details'].values()))

    def test_ping_outcomes(self):
        summary = "echo '4 packets transmitted, 3 received, 25% packet loss'\necho 'rtt min/avg/max/mdev = 0.1/0.2/0.3/0.1 ms'\n"
        env, _ = self.helpers(ping=summary)
        result = self.report('ping', '127.0.0.1', '--count', '4', expected=3, env=env)[0]
        self.assertEqual((result['status'], result['details']['packet_loss']), ('WARN', '25%'))
        env, _ = self.helpers(ping="echo '1 packets transmitted, 0 received, 100% packet loss'\nexit 1\n")
        self.assertEqual(self.report('ping', '127.0.0.1', '--count', '1', expected=1, env=env)[0]['status'], 'FAIL')
        env, _ = self.helpers()  # no ping helper at all
        result = self.report('ping', '127.0.0.1', '--port', self.http.server_port, '--count', '1', expected=3, env=env)[0]
        self.assertIn('TCP fallback', result['details']['method'])
        result = self.report('ping', '127.0.0.1', '--port', self.closed_port(), '--count', '1', expected=1, env=env)[0]
        self.assertEqual(result['status'], 'FAIL')
        env, _ = self.helpers(ping=f"{shutil.which('sleep')} 30\n")
        result = self.report('ping', '127.0.0.1', '--count', '1', '--timeout', '1', expected=1, env=env)[0]
        self.assertIn('deadline', result['summary'])
        env, helper = self.helpers(ping='printf "%s\\n" "$@" > "${0%/*}/args"\n'
                                        "echo '1 packets transmitted, 1 received, 0% packet loss'\n")
        self.run_netx('ping', '-n', '--count', '1', expected=2)  # an option-like target is rejected
        self.report('ping', 'localhost', '--count', '1', '-4', env=env)
        args = (helper / 'args').read_text().splitlines()
        self.assertEqual(args[-2:], ['--', 'localhost'])
        self.assertIn('-4', args)

    def test_trace_outcomes(self):
        env, _ = self.helpers(traceroute='echo boom\nexit 2\n')
        self.assertEqual(self.report('trace', '127.0.0.1', expected=1, env=env)[0]['status'], 'FAIL')
        env, _ = self.helpers(traceroute="echo '1 127.0.0.1 0.1 ms !H'\n")
        self.assertEqual(self.report('trace', '127.0.0.1', expected=3, env=env)[0]['status'], 'WARN')
        env, _ = self.helpers(traceroute="echo 'socket: Operation not permitted'\nexit 1\n")
        self.assertEqual(self.report('trace', '127.0.0.1', expected=3, env=env)[0]['status'], 'SKIPPED')
        env, _ = self.helpers(traceroute=f"{shutil.which('sleep')} 30\n")
        result = self.report('trace', '127.0.0.1', '--max-hops', '1', '--timeout', '1', expected=1, env=env)[0]
        self.assertIn('deadline', result['summary'])
        env, helper = self.helpers(traceroute='printf "%s\\n" "$@" > "${0%/*}/args"\n'
                                              "echo '1 127.0.0.1 0.1 ms'\n")
        self.report('trace', '127.0.0.1', '-4', env=env)
        self.assertEqual((helper / 'args').read_text().splitlines()[-2:], ['--', '127.0.0.1'])

if __name__ == '__main__':
    unittest.main()
