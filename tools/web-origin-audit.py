#!/usr/bin/env python3
"""Passive, per-vhost inspection of Centmin Mod's on-disk Nginx configuration."""
import argparse
import datetime
import fnmatch
import ipaddress
import json
import os
import posixpath
import re
import shlex
import stat
import subprocess
from collections import namedtuple


NGINX = '/usr/local/sbin/nginx'
MAX_BYTES = 32 * 1024 * 1024
Directive = namedtuple('Directive', 'name args body chain')
# Nginx opens quotes only at a word boundary. An apostrophe inside a word is literal.
TOKEN = re.compile(r"""[ \t\r\n]+|\#[^\n]*|[{};]
    | "(?:\\.|[^"\\])*" (?=[ \t\r\n;{)]|$)
    | '(?:\\.|[^'\\])*' (?=[ \t\r\n;{)]|$)
    | (?!['"])(?:\\.|\$\{\w+\}|[^ \t\r\n{;\\])+""", re.S | re.X)
MARKER = re.compile(r'^# configuration file (/[^\r\n]+):\n', re.M)
REALIP = ('set_real_ip_from', 'real_ip_header', 'real_ip_recursive')


class Unsupported(ValueError):
    """Cannot establish the configuration from this input."""


def read_text(path):
    fd = os.open(str(path), os.O_RDONLY | os.O_NONBLOCK)
    with os.fdopen(fd, 'rb') as stream:
        if not stat.S_ISREG(os.fstat(fd).st_mode):
            raise Unsupported()
        data = stream.read(MAX_BYTES + 1)
    if len(data) > MAX_BYTES:
        raise Unsupported()
    return data.decode('utf-8')


def directives(source):
    root = []
    stack = [root]
    words = []
    pos = 0
    while pos < len(source):
        token = TOKEN.match(source, pos)
        if not token:
            raise Unsupported()
        word = token.group()
        pos = token.end()
        if word[0] in " \t\r\n" or word.startswith('#'):
            continue
        if word == '}':
            if words or len(stack) == 1:
                raise Unsupported()
            stack.pop()
        elif word in (';', '{'):
            if not words or len(stack) > 64:
                raise Unsupported()
            body = [] if word == '{' else None
            stack[-1].append(Directive(words[0], words[1:], body, ()))
            if body is not None:
                stack.append(body)
            words = []
        else:
            if word[0] in ('"', "'"):
                word = word[1:-1]
            words.append(word)
    if words or len(stack) != 1:
        raise Unsupported()
    return root


class Configuration:
    """Use one source throughout: installed files OR the supplied dump."""
    def __init__(self, main):
        self.main = main
        self.base = posixpath.dirname(main)
        self.files = {}
        self.dump_sections = {}
        self.from_disk = True
        self.budget = 300000
        self.bytes_left = MAX_BYTES

    @classmethod
    def from_dump(cls, text):
        if len(text) > MAX_BYTES:
            raise Unsupported()
        markers = list(MARKER.finditer(text))
        if not markers or text[:markers[0].start()].strip():
            raise Unsupported()
        result = cls(markers[0][1])
        result.from_disk = False
        for index, marker in enumerate(markers):
            name = marker[1]
            end = markers[index + 1].start() if index + 1 < len(markers) else len(text)
            if name in result.dump_sections:
                raise Unsupported()
            result.dump_sections[name] = text[marker.end():end]
        return result

    def load(self, path):
        if path not in self.files:
            if self.from_disk:
                text = read_text(path)
                self.bytes_left -= len(text.encode('utf-8'))
                if self.bytes_left < 0:
                    raise Unsupported()
            elif path in self.dump_sections:
                text = self.dump_sections[path]
            else:
                raise Unsupported()
            self.files[path] = directives(text)
        return self.files[path]

    def matching(self, directory, base):
        if self.from_disk:
            # glob.glob silently ignores unreadable directories. Auditing must report unknown.
            names = [name for name in os.listdir(directory) if fnmatch.fnmatchcase(name, base)]
        else:
            names = [posixpath.basename(p) for p in self.dump_sections if posixpath.dirname(p) == directory
                     and fnmatch.fnmatchcase(posixpath.basename(p), base)]
        return sorted(posixpath.join(directory, name) for name in names
                      if base.startswith('.') or not name.startswith('.'))

    def expand(self, nodes, chain=()):
        for node in nodes:
            self.budget -= 1
            if self.budget < 0:
                raise Unsupported()
            if node.name != 'include':
                yield node._replace(chain=chain) if node.body is not None else node
                continue
            if len(node.args) != 1 or node.body is not None:
                raise Unsupported()
            # Preserve '..' after symlinks: the filesystem and nginx -T use this path.
            pattern = posixpath.join(self.base, node.args[0])
            if any(c in pattern for c in '$\\[]') or any(c in posixpath.dirname(pattern) for c in '*?'):
                raise Unsupported()
            directory, base = posixpath.split(pattern)
            if '*' in base or '?' in base:
                matches = self.matching(directory, base)
            else:
                matches = [pattern]
            for path in matches:
                if path in chain or len(chain) >= 64:
                    raise Unsupported()
                yield from self.expand(self.load(path), chain + (path,))


def values(nodes, name):
    return [n.args for n in nodes if n.name == name and n.body is None]


def settings(nodes, inherited, scope):
    result = inherited.copy()
    for key in REALIP + ('ssl_verify_client',):
        found = values(nodes, key)
        if found:
            if any(len(args) != 1 for args in found) or (key != 'set_real_ip_from' and len(found) != 1):
                raise Unsupported()
            result[key] = ([a[0] for a in found], scope)
    return result


def numeric_network(value, strict=True):
    # Older EL interpreters accept some zero-prefixed octets that newer versions reject.
    address = value.split('/', 1)[0]
    if '%' in value or ('.' in address and re.search(r'(?:^|[.:])0[0-9]+(?=\.|$)', address)):
        raise ValueError()
    return ipaddress.ip_network(value, strict=strict)


def snapshot(path):
    lines = read_text(path).splitlines()
    if not lines or not re.fullmatch(r'# date: [0-9]{4}-[0-9]{2}-[0-9]{2}', lines[0]):
        raise Unsupported()
    date = lines[0][8:]
    datetime.datetime.strptime(date, '%Y-%m-%d')
    nets = [numeric_network(line.strip()) for line in lines[1:]
            if line.strip() and not line.lstrip().startswith('#')]
    if {n.version for n in nets} != {4, 6} or any(n.prefixlen == 0 for n in nets):
        raise Unsupported()
    return date, nets


def finding(rows, scope, check, status, **evidence):
    rows.append(dict(scope=scope, check=check, status=status, evidence=evidence))


def proxy_checks(rows, conf, scope, mode, reference):
    raw, origin = conf['set_real_ip_from']
    nets = set()
    unresolved = 0
    for value in raw:
        if value == 'unix:':
            continue
        try:
            if not re.fullmatch(r'[0-9A-Fa-f:./]+', value):
                raise ValueError()
            nets.add(numeric_network(value, strict=False))
        except ValueError:
            unresolved += 1
    header, header_scope = conf['real_ip_header']
    known_headers = {'x-forwarded-for': 'X-Forwarded-For', 'cf-connecting-ip': 'CF-Connecting-IP',
                     'x-real-ip': 'X-Real-IP', 'proxy_protocol': 'proxy_protocol'}
    name = known_headers.get(header[0].lower(), 'other')
    recursive, recursive_scope = conf['real_ip_recursive']
    rec = recursive[0] if recursive[0] in ('on', 'off') else 'unknown'
    header_status = 'pass'
    if name == 'other' or rec == 'unknown':
        header_status = 'unknown'
    elif mode == 'proxy-only' and (name not in ('X-Forwarded-For', 'CF-Connecting-IP') or rec == 'on'):
        header_status = 'warning'
    finding(rows, scope, 'real_ip_header', header_status,
            header=name, source=header_scope, recursive=rec, recursive_source=recursive_scope)
    for family in (4, 6):
        configured = sorted(n for n in nets if n.version == family)
        combined = list(ipaddress.collapse_addresses(configured))
        broad = any(n.prefixlen == 0 for n in combined)
        detail = dict(cidrs=list(map(str, configured)), source=origin, trusts_entire_family=broad,
                      trusts_all_unix_sockets='unix:' in raw, unresolved_trust_entries=unresolved)
        status = 'unknown'
        if reference and mode != 'tunnel':
            date, networks = reference
            expected = [n for n in networks if n.version == family]
            expected_union = list(ipaddress.collapse_addresses(expected))
            # Compare address coverage; the same set may use different CIDR boundaries.
            missing = [str(n) for n in expected if not covered(n, combined)]
            extra = [str(n) for n in configured if not covered(n, expected_union)]
            detail.update(snapshot_date=date, missing_or_partial=missing, outside_snapshot=extra)
            if extra or (missing and not unresolved):
                status = 'warning'
            elif not unresolved:
                status = 'pass'
        if broad or 'unix:' in raw or (mode == 'proxy-only' and not configured and not unresolved):
            status = 'warning'
        finding(rows, scope, 'trusted_ipv{}'.format(family), status, **detail)


def covered(network, ranges):
    return any(network.network_address in item and network.broadcast_address in item for item in ranges)


def listener(args):
    if not args:
        return dict(bind='unknown', tls='unknown')
    value = args[0]
    options = args[1:]
    tls = 'explicit' if 'ssl' in options or 'quic' in options else 'unspecified'
    unknown = dict(bind='unknown', tls=tls)
    if value.startswith('unix:'):
        return dict(bind='unix', tls=tls) if len(value) > 5 else unknown
    if re.fullmatch(r'[0-9]{1,5}', value):
        address, port = '*', int(value)
    else:
        match = re.fullmatch(r'(\[[0-9a-fA-F:.]+\]|\*|[0-9.]+)(?::([0-9]{1,5}))?', value)
        if not match:
            return unknown
        address = match[1]
        if address.startswith('[') and ':' not in address:
            return unknown
        port = int(match[2] or 80)
    try:
        address = '0.0.0.0' if address == '*' else address.strip('[]')
        if not 1 <= port <= 65535:
            return unknown
        ip = numeric_network(address).network_address
    except ValueError:
        return unknown
    return dict(bind='loopback' if ip.is_loopback else 'non-loopback', address=str(ip), port=port,
                tls=tls, transport='udp' if 'quic' in options else 'tcp')


def location_checks(rows, config, nodes, inherited, scope, mode, reference, early_scope):
    for index, block in enumerate((n for n in nodes if n.name == 'location'), 1):
        local = list(config.expand(block.body or [], block.chain))
        child = scope + '/location[{}]'.format(index)
        if values(local, 'ssl_verify_client'):
            raise Unsupported()
        effective = settings(local, inherited, child)
        if effective != inherited:
            findings = []
            proxy_checks(findings, effective, child, mode, reference)
            if early_scope:
                # A successful post-read rewrite prevents a later preaccess rewrite.
                for item in findings:
                    item['evidence']['earlier_real_ip_scope'] = early_scope
                    if item['status'] == 'pass':
                        item['status'] = 'unknown'
            rows.extend(findings)
        location_checks(rows, config, local, effective, child, mode, reference, early_scope)


def inspect_nginx(rows, config, host, mode, reference):
    main = list(config.expand(config.load(config.main), (config.main,)))
    blocks = [n for n in main if n.name == 'http' and n.body is not None]
    if len(blocks) != 1:
        raise Unsupported()
    http = list(config.expand(blocks[0].body, blocks[0].chain))
    defaults = {'set_real_ip_from': ([], 'default'), 'real_ip_header': (['X-Real-IP'], 'default'),
                'real_ip_recursive': (['off'], 'default'), 'ssl_verify_client': (['off'], 'default')}
    parent = settings(http, defaults, 'http')
    matches = []
    others = 0
    for block in (n for n in http if n.name == 'server' and n.body is not None):
        nodes = list(config.expand(block.body, block.chain))
        sockets = [listener(a) for a in values(nodes, 'listen')] or [listener([])]
        names = [name.lower() for group in values(nodes, 'server_name') for name in group]
        if host in names or '.' + host in names:
            matches.append((nodes, sockets))
        elif any(s['bind'] not in ('loopback', 'unix') for s in sockets):
            others += 1
    finding(rows, 'http', 'exact_vhost', 'pass' if matches else 'unknown',
            matching_server_blocks=len(matches), other_servers_with_nonlocal_or_unknown_bind=others)
    seen = set()
    for index, (nodes, sockets) in enumerate(matches, 1):
        scope = 'server[{}]'.format(index)
        conf = settings(nodes, parent, 'server')
        proxy_checks(rows, conf, scope, mode, reference)
        for sock, args in zip(sockets, values(nodes, 'listen') or [[]]):
            key = (sock.get('address'), sock.get('port'), sock.get('transport'))
            if sock['bind'] == 'unix':
                key = ('unix', args[0])
            if key in seen and sock['bind'] != 'unknown':
                raise Unsupported()
            seen.add(key)
            finding(rows, scope, 'listener', 'unknown' if sock['bind'] == 'unknown' else 'pass', **sock)
            if mode == 'tunnel' and sock['bind'] not in ('loopback', 'unix'):
                candidate = 'unknown' if sock['bind'] == 'unknown' else 'warning'
                finding(rows, scope, 'separate_ingress_candidate', candidate, **sock)
            if sock['tls'] == 'explicit':
                verify, source = conf['ssl_verify_client']
                value = verify[0] if verify[0] in ('on', 'off', 'optional', 'optional_no_ca') else 'unknown'
                status = 'not_applicable'
                if value == 'unknown':
                    status = 'unknown'
                elif value == 'on':
                    status = 'pass'
                elif mode == 'tunnel' and sock['bind'] == 'unknown':
                    status = 'unknown'
                elif mode == 'proxy-only' or (mode == 'tunnel' and sock['bind'] == 'non-loopback'):
                    status = 'warning'
                finding(rows, scope, 'tls_client_verification', status,
                        configured=value, source=source, listener=sock)
            elif mode == 'proxy-only':
                finding(rows, scope, 'tls_client_verification', 'unknown', listener=sock)
        early_scope = scope if conf['set_real_ip_from'][0] else None
        location_checks(rows, config, nodes, conf, scope, mode, reference, early_scope)


def csf_ports(rows, path):
    try:
        config = read_text(path) if path else ''
    except (OSError, ValueError):
        config = ''
    for family in (4, 6):
        for protocol in ('TCP', 'UDP'):
            key = protocol + ('6' if family == 6 else '') + '_IN'
            lines = re.findall(r'^[ \t]*' + key + r'[ \t]*=([^\n]*)$', config, re.M)
            ports = None
            if len(lines) == 1:
                m = re.fullmatch(r'\s*"([0-9,: \t]*)"\s*(?:#.*)?', lines[0])
                if m:
                    ranges = []
                    for item in m[1].split(',') if m[1].strip() else []:
                        span = item.strip().split(':')
                        if len(span) > 2 or not all(re.fullmatch(r'\d{1,5}', v) for v in span):
                            break
                        lo, hi = int(span[0]), int(span[-1])
                        if not 1 <= lo <= hi <= 65535:
                            break
                        ranges.append((lo, hi))
                    else:
                        ports = [p for p in (80, 443) if any(lo <= p <= hi for lo, hi in ranges)]
            finding(rows, 'csf.conf', key, 'unknown' if ports is None else 'pass', listed_web_ports=ports)


def installed_configuration():
    # -V reads build metadata. -t and -T can create logs and temporary directories.
    run = subprocess.run([NGINX, '-V'], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.PIPE, timeout=10, check=True)
    for line in run.stderr.decode('utf-8').splitlines():
        if line.startswith('configure arguments:'):
            flags = shlex.split(line.split(':', 1)[1])
            paths = [f[len('--conf-path='):] for f in flags if f.startswith('--conf-path=')]
            if len(paths) == 1 and posixpath.isabs(paths[0]):
                return Configuration(paths[0])
    raise Unsupported()


def collect(args):
    rows = []
    reference = None
    if args.cf_snapshot:
        try:
            reference = snapshot(args.cf_snapshot)
        except (OSError, ValueError):
            finding(rows, 'input', 'cf_snapshot', 'unknown', reason='unreadable or invalid dated dual-stack snapshot')
    try:
        if args.nginx_dump:
            config = Configuration.from_dump(read_text(args.nginx_dump))
        else:
            config = installed_configuration()
        local = []
        inspect_nginx(local, config, args.vhost, args.mode, reference)
        rows.extend(local)
    except OSError:
        finding(rows, 'nginx', 'configuration', 'unknown', reason='binary or configuration input unavailable')
    except subprocess.SubprocessError:
        finding(rows, 'nginx', 'configuration', 'unknown', reason='nginx build information unavailable')
    except (ValueError, RecursionError):
        finding(rows, 'nginx', 'configuration', 'unknown', reason='ambiguous, invalid or unsupported configuration')
    csf_path = args.csf_config
    if not csf_path and not args.nginx_dump:
        csf_path = '/etc/csf/csf.conf'
    csf_ports(rows, csf_path)
    if args.mode == 'tunnel':
        finding(rows, 'tunnel', 'authenticated_origin_pulls', 'not_applicable')
    finding(rows, 'origin', 'aop_identity', 'unknown' if args.mode == 'proxy-only' else 'not_applicable')
    finding(rows, 'origin', 'running_worker_configuration', 'unknown')
    finding(rows, 'origin', 'edge_configuration', 'unknown')
    finding(rows, 'origin', 'public_reachability', 'unknown')
    source = 'supplied_dump' if args.nginx_dump else 'installed_config_files'
    return dict(vhost=args.vhost, mode=args.mode, nginx_source=source, findings=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vhost', required=True, help='exact DNS server name')
    parser.add_argument('--mode', required=True, choices=('proxy-only', 'direct/mixed', 'tunnel'))
    parser.add_argument('--nginx-dump', help='read saved nginx -T stdout instead of inspecting installed files')
    parser.add_argument('--cf-snapshot', help='offline CIDR list starting with # date: YYYY-MM-DD')
    parser.add_argument('--csf-config', help='read this CSF configuration instead of the host default')
    parser.add_argument('--json', action='store_true', help='emit machine-readable findings')
    args = parser.parse_args()
    args.vhost = args.vhost.lower()
    if args.vhost.endswith('.'):
        args.vhost = args.vhost[:-1]
    if len(args.vhost) > 253 or not all(re.fullmatch(r'[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?', s)
                                        for s in args.vhost.split('.')):
        parser.error('expected an exact DNS name')
    report = collect(args)
    if args.json:
        print(json.dumps(report, sort_keys=True))
    else:
        print('{} ({}) - {}'.format(args.vhost, args.mode, report['nginx_source']))
        for row in report['findings']:
            detail = ' '.join('{}={}'.format(k, json.dumps(v, sort_keys=True)) for k, v in row['evidence'].items())
            print('{:14} {} {} {}'.format(row['status'], row['scope'], row['check'], detail).rstrip())
    # Diagnostic findings are data; automation should select the checks it requires.
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
