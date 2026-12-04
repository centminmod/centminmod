#!/usr/bin/env python3
"""Offline fixtures for web-origin-audit; runs on EL8's Python 3.6 or newer."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


TOOLS = Path(__file__).resolve().parent
SCRIPT = TOOLS / 'web-origin-audit.py'
FIX = TOOLS / 'fixtures' / 'web-origin-audit'
# Importing the command during fixture tests must not write into the checkout.
sys.dont_write_bytecode = True
SPEC = importlib.util.spec_from_file_location('audit', str(SCRIPT))
audit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(audit)

BASE = '/usr/local/nginx/conf/'
TRUST = (FIX / 'trust.conf').read_text()
SNAPSHOT = '# date: 2026-12-04\n192.0.2.0/24\n2001:db8::/32\n'
CSF = 'TCP_IN = "22,80,440:450"\nTCP6_IN = ""\nUDP_IN = "443"\nUDP6_IN = "53"\n'


def dump(*files):
    return ''.join('# configuration file {}{}:\n{}\n'.format(BASE, name, body) for name, body in files)


def config(server='', http='', listen='127.0.0.1:443 ssl'):
    return dump(('nginx.conf', 'events {} http { ' + http + ' server { listen ' + listen
                 + '; server_name forum.example; ' + server + ' } }'))


class AuditTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.ngx = self.root / 'dump'
        self.cf = self.root / 'cidrs'
        self.csf = self.root / 'csf.conf'
        self.cf.write_text(SNAPSHOT)
        self.csf.write_text(CSF)

    def run_audit(self, data, mode='proxy-only', extra=(), human=False):
        if not self.ngx.exists() or self.ngx.read_text() != data:
            self.ngx.write_text(data)
        arguments = [str(SCRIPT), '--vhost', 'forum.example', '--mode', mode,
                     '--nginx-dump', str(self.ngx)] + list(extra)
        if not human:
            arguments.append('--json')
        stream = io.StringIO()
        # Offline mode must never launch a program, including the existing realip probe.
        with patch.object(sys, 'argv', arguments), patch.object(audit.subprocess, 'run',
                side_effect=AssertionError('unexpected process')), contextlib.redirect_stdout(stream):
            self.assertEqual(audit.main(), 0)
        output = stream.getvalue()
        self.assertNotIn('private-fixture-marker', output)
        return output if human else json.loads(output)['findings']

    def row(self, rows, name, scope=None):
        matches = [r for r in rows if r['check'] == name and (scope is None or r['scope'] == scope)]
        self.assertEqual(len(matches), 1, (name, scope, matches))
        return matches[0]

    def test_fixture_dump_scopes_and_offline_inputs_unchanged(self):
        data = dump(('nginx.conf', (FIX / 'nginx.conf').read_text()), ('trust.conf', TRUST))
        self.ngx.write_text(data)
        paths = (self.ngx, self.cf, self.csf)
        baseline = [(p.read_bytes(), p.stat().st_mtime_ns) for p in paths]
        rows = self.run_audit(data, extra=('--cf-snapshot', str(self.cf), '--csf-config', str(self.csf)))
        self.assertEqual([(p.read_bytes(), p.stat().st_mtime_ns) for p in paths], baseline)
        self.assertEqual(set(self.root.iterdir()), set(paths))
        for family in (4, 6):
            trust = self.row(rows, 'trusted_ipv{}'.format(family))
            self.assertEqual(trust['status'], 'pass')
            self.assertEqual(trust['evidence']['source'], 'http')
        self.assertEqual(self.row(rows, 'real_ip_header')['evidence']['header'], 'X-Forwarded-For')
        for k, expected in [('TCP_IN', [80, 443]), ('TCP6_IN', []), ('UDP_IN', [443]), ('UDP6_IN', [])]:
            self.assertEqual(self.row(rows, k)['evidence']['listed_web_ports'], expected)
        self.assertEqual(self.row(rows, 'public_reachability')['status'], 'unknown')
        self.assertIn('forum.example', self.run_audit(data, human=True))

    def test_relative_nested_and_repeated_include_at_caller_scope(self):
        data = dump(('nginx.conf', 'http { include trust.conf; include sites/*.conf; }'),
                    ('sites/a.conf', 'server { listen 443 ssl; server_name forum.example; '
                     'include policy.conf; location / { include trust.conf; } }'),
                    ('sites/b.conf', 'server { listen 8443 ssl; server_name other.example; include policy.conf; }'),
                    ('policy.conf', 'set_real_ip_from 198.51.100.10; ssl_verify_client on;'),
                    ('trust.conf', TRUST))
        rows = self.run_audit(data, extra=('--cf-snapshot', str(self.cf)))
        self.assertEqual(self.row(rows, 'tls_client_verification')['evidence']['configured'], 'on')
        self.assertEqual(self.row(rows, 'aop_identity')['status'], 'unknown')
        self.assertEqual(self.row(rows, 'trusted_ipv6', 'server[1]')['status'], 'warning')
        self.assertEqual(self.row(rows, 'trusted_ipv6', 'server[1]/location[1]')['status'], 'unknown')
        self.assertEqual(self.row(rows, 'trusted_ipv4', 'server[1]')['evidence']['outside_snapshot'],
                         ['198.51.100.10/32'])

    def test_default_untrusted_and_optional_verification(self):
        rows = self.run_audit(config('ssl_verify_client optional;'))
        self.assertEqual(self.row(rows, 'trusted_ipv4')['status'], 'warning')
        self.assertEqual(self.row(rows, 'real_ip_header')['status'], 'warning')
        self.assertEqual(self.row(rows, 'tls_client_verification')['status'], 'warning')
        rows = self.run_audit(config('ssl_verify_client off;', 'ssl_verify_client on;'))
        self.assertEqual(self.row(rows, 'tls_client_verification')['evidence']['source'], 'server')

    def test_snapshot_subdivision_extra_trust_and_an_entire_family(self):
        policy = ('set_real_ip_from 192.0.2.0/25; set_real_ip_from 192.0.2.128/25; '
                  'set_real_ip_from ::/1; set_real_ip_from 8000::/1;')
        rows = self.run_audit(config(policy), extra=('--cf-snapshot', str(self.cf)))
        self.assertEqual(self.row(rows, 'trusted_ipv4')['status'], 'pass')
        self.assertTrue(self.row(rows, 'trusted_ipv6')['evidence']['trusts_entire_family'])
        self.assertEqual(self.row(rows, 'trusted_ipv6')['status'], 'warning')

    def test_unix_trust_and_recursive_override(self):
        data = config('real_ip_recursive on; set_real_ip_from unix:;', TRUST)
        rows = self.run_audit(data, extra=('--cf-snapshot', str(self.cf)))
        self.assertEqual(self.row(rows, 'real_ip_header')['evidence']['recursive_source'], 'server')
        self.assertEqual(self.row(rows, 'trusted_ipv4')['status'], 'warning')
        self.assertTrue(self.row(rows, 'trusted_ipv4')['evidence']['trusts_all_unix_sockets'])

    def test_dump_cannot_resolve_include_from_host(self):
        path = self.root / 'host-only.conf'
        path.write_text(TRUST)
        rows = self.run_audit(config('include "{}";'.format(path)))
        self.assertEqual(self.row(rows, 'configuration')['status'], 'unknown')

    def test_location_custom_header_and_unresolved_sources_redacted(self):
        data = config('location /private-fixture-marker { real_ip_header private-fixture-marker; '
                      'set_real_ip_from private-fixture-marker.example; }', TRUST)
        rows = self.run_audit(data)
        scope = 'server[1]/location[1]'
        self.assertEqual(self.row(rows, 'real_ip_header', scope)['status'], 'unknown')
        self.assertEqual(self.row(rows, 'trusted_ipv4', scope)['evidence']['unresolved_trust_entries'], 1)

    def test_mixed_and_tunnel_listeners(self):
        rows = self.run_audit(config(), mode='direct/mixed')
        self.assertEqual(self.row(rows, 'aop_identity')['status'], 'not_applicable')
        for additional in ('', 'listen [2001:db8::1]:8443 ssl;'):
            rows = self.run_audit(config(additional), mode='tunnel')
            self.assertEqual(self.row(rows, 'authenticated_origin_pulls')['status'], 'not_applicable')
            self.assertEqual(any(r['check'] == 'separate_ingress_candidate' for r in rows), bool(additional))
            if additional:
                self.assertEqual(self.row(rows, 'separate_ingress_candidate')['evidence']['port'], 8443)

    def test_ambiguous_and_missing_data(self):
        for data in (dump(('nginx.conf', 'http { include missing.conf; }')),
                     dump(('nginx.conf', 'include nginx.conf;')),
                     dump(('nginx.conf', 'http { include ${dynamic}; }')),
                     dump(('nginx.conf', 'http { server {')),
                     dump(('nginx.conf', 'http { server { listen 80; server_name forum.example; } '
                           'server { listen 80; server_name forum.example; } }'))):
            self.assertEqual(self.row(self.run_audit(data), 'configuration')['status'], 'unknown')
        rows = self.run_audit(config().replace('forum.example', '*.example'))
        self.assertEqual(self.row(rows, 'exact_vhost')['status'], 'unknown')

    def test_bad_snapshot_and_unavailable_firewall(self):
        self.cf.write_text('# date: 2026-02-31\nprivate-fixture-marker\n')
        self.csf.write_text('TCP6_IN = "$(private-fixture-marker)"\nTCP_IN = "80"\nTCP_IN = "443"\n')
        rows = self.run_audit(config(), extra=('--cf-snapshot', str(self.cf), '--csf-config', str(self.csf)))
        self.assertEqual(self.row(rows, 'cf_snapshot')['status'], 'unknown')
        for key in ('TCP_IN', 'TCP6_IN', 'UDP_IN', 'UDP6_IN'):
            self.assertEqual(self.row(rows, key)['status'], 'unknown')

    def test_host_command_and_failure_are_redacted(self):
        args = type('Args', (), dict(vhost='forum.example', mode='proxy-only', nginx_dump=None,
                                    cf_snapshot=None, csf_config=str(self.csf)))
        with patch.object(audit.subprocess, 'run', side_effect=subprocess.CalledProcessError(
                1, 'private-fixture-marker')) as command:
            report = audit.collect(args)
        self.assertEqual(command.call_args[0][0], ['/usr/local/sbin/nginx', '-V'])
        self.assertEqual(self.row(report['findings'], 'configuration')['status'], 'unknown')
        self.assertNotIn('private-fixture-marker', json.dumps(report))

    def test_installed_file_graph_matches_dump(self):
        config_path = self.root / 'nginx.conf'
        config_path.write_text((FIX / 'nginx.conf').read_text().replace('include trust.conf;', 'include *.inc;'))
        (self.root / 'trust.inc').write_text(TRUST)
        args = type('Args', (), dict(vhost='forum.example', mode='proxy-only', nginx_dump=None,
                                    cf_snapshot=str(self.cf), csf_config=str(self.csf)))
        version = ('configure arguments: --conf-path=' + str(config_path)).encode()
        baseline = {p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in self.root.iterdir()}
        with patch.object(audit.subprocess, 'run', return_value=subprocess.CompletedProcess(
                [], 0, stderr=version)) as command:
            report = audit.collect(args)
        self.assertEqual(command.call_count, 1)
        self.assertEqual(command.call_args[0][0], ['/usr/local/sbin/nginx', '-V'])
        self.assertEqual(baseline, {p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in self.root.iterdir()})
        rows = self.run_audit(dump(('nginx.conf', config_path.read_text()), ('trust.inc', TRUST)),
                              extra=('--cf-snapshot', str(self.cf), '--csf-config', str(self.csf)))
        self.assertEqual(report['findings'], rows)

    def test_symlink_then_parent_selects_the_same_policy_as_nginx(self):
        target = self.root / 'releases' / 'current'
        target.mkdir(parents=True)
        (self.root / 'active').symlink_to(target)
        main = self.root / 'nginx.conf'
        main.write_text('http { server { listen 443 ssl; server_name forum.example; '
                        'include active/../policy.conf; } }')
        (self.root / 'policy.conf').write_text('ssl_verify_client on;')
        policy = self.root / 'active/../policy.conf'
        policy.write_text('ssl_verify_client optional;')
        exported = '# configuration file {}:\n{}\n# configuration file {}:\n{}\n'.format(
            main, main.read_text(), policy, policy.read_text())
        for source in (audit.Configuration(str(main)), audit.Configuration.from_dump(exported)):
            rows = []
            audit.inspect_nginx(rows, source, 'forum.example', 'proxy-only', None)
            self.assertEqual(self.row(rows, 'tls_client_verification')['status'], 'warning')

    def test_literal_apostrophe_does_not_hide_the_next_directive(self):
        data = config("add_header X-First it's; set_real_ip_from 192.0.2.0/24; add_header X-Last it's;")
        trust = self.row(self.run_audit(data), 'trusted_ipv4')
        self.assertEqual(trust['evidence']['cidrs'], ['192.0.2.0/24'])
        broken = config('add_header X-First "unterminated;')
        self.assertEqual(self.row(self.run_audit(broken), 'configuration')['status'], 'unknown')

    def test_opaque_unrelated_dump_section_is_not_an_http_policy(self):
        data = config() + '# configuration file /unrelated/lua.inc:\n-- script body\n'
        self.assertEqual(self.row(self.run_audit(data), 'exact_vhost')['status'], 'pass')

    def test_zero_prefixed_address_is_unresolved_on_all_supported_versions(self):
        rows = self.run_audit(config('set_real_ip_from 001.2.3.0/24;', listen='001.2.3.4:443 ssl'))
        self.assertEqual(self.row(rows, 'trusted_ipv4')['evidence']['unresolved_trust_entries'], 1)
        self.assertEqual(self.row(rows, 'listener')['status'], 'unknown')

    def test_unknown_tunnel_binding_is_not_a_confirmed_candidate(self):
        rows = self.run_audit(config(listen='origin.example:443 ssl'), mode='tunnel')
        self.assertEqual(self.row(rows, 'separate_ingress_candidate')['status'], 'unknown')
        self.assertEqual(self.row(rows, 'tls_client_verification')['status'], 'unknown')

    def test_cycle_across_block_boundaries(self):
        for data in (dump(('nginx.conf', 'http { include nginx.conf; }')),
                     dump(('nginx.conf', 'http { include site.conf; }'),
                          ('site.conf', 'server { server_name forum.example; include site.conf; }'))):
            self.assertEqual(self.row(self.run_audit(data), 'configuration')['status'], 'unknown')

    def test_unix_socket_identity_and_trust(self):
        server = 'server { listen unix:/run/private-fixture-marker; server_name forum.example; }'
        rows = self.run_audit(dump(('nginx.conf', 'http {' + server + server + '}')))
        self.assertEqual(self.row(rows, 'configuration')['status'], 'unknown')
        rows = self.run_audit(config('set_real_ip_from unix:;'))
        self.assertEqual(self.row(rows, 'trusted_ipv6')['evidence']['unresolved_trust_entries'], 0)

    def test_literal_name_and_leading_dot_on_separate_listeners(self):
        data = dump(('nginx.conf', 'http { server { listen 80; server_name forum.example; } '
                     'server { listen 443 ssl; server_name .forum.example; } }'))
        rows = self.run_audit(data)
        self.assertEqual(self.row(rows, 'exact_vhost')['evidence']['matching_server_blocks'], 2)
        self.assertEqual(self.row(rows, 'tls_client_verification', 'server[2]')['status'], 'warning')

    def test_listener_address_grammar_and_option_position(self):
        self.assertEqual(audit.listener(['ssl'])['tls'], 'unspecified')
        for addr in ('[::1', '::1', '８０', '[192.0.2.1]'):
            self.assertEqual(audit.listener([addr])['bind'], 'unknown')
        self.assertEqual(audit.listener(['[::ffff:192.0.2.1]:443', 'ssl'])['port'], 443)
        rows = self.run_audit(config('location / { ssl_verify_client on; }'))
        self.assertEqual(self.row(rows, 'configuration')['status'], 'unknown')

    def test_partial_snapshot_quic_and_recursive_status(self):
        rows = self.run_audit(config('set_real_ip_from 192.0.2.0/25; real_ip_recursive on; '
                                     'real_ip_header X-Forwarded-For;', listen='443 quic'),
                              extra=('--cf-snapshot', str(self.cf)))
        trust = self.row(rows, 'trusted_ipv4')
        self.assertEqual(trust['status'], 'warning')
        self.assertEqual(trust['evidence']['missing_or_partial'], ['192.0.2.0/24'])
        self.assertEqual(self.row(rows, 'listener')['evidence']['transport'], 'udp')
        self.assertEqual(self.row(rows, 'real_ip_header')['status'], 'warning')
        legacy = self.run_audit(config('ssl on;', listen='443'))
        self.assertEqual(self.row(legacy, 'tls_client_verification')['status'], 'unknown')

    def test_cli_exit_semantics(self):
        def call(*args):
            return subprocess.run([sys.executable, str(SCRIPT)] + list(args), stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE)
        self.assertEqual(call('--help').returncode, 0)
        self.assertEqual(call('--vhost', 'bad/host', '--mode', 'tunnel').returncode, 2)
        result = call('--vhost', 'forum.example', '--mode', 'tunnel', '--nginx-dump', str(self.ngx), '--json')
        self.assertEqual(result.returncode, 0)
        self.assertEqual(self.row(json.loads(result.stdout)['findings'], 'configuration')['status'], 'unknown')


if __name__ == '__main__':
    unittest.main()
