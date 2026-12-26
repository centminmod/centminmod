#!/usr/bin/env python3
"""PostgreSQL install rules, version lock exceptions and settings, with stubbed commands.

No services or packages touched. tools/test-postgresql-container.sh runs the real thing."""
from pathlib import Path
import re
import subprocess
import tempfile

REPO = Path(__file__).resolve().parents[1]
INSTALL = (REPO / 'inc/postgresql.inc').read_text()
SUBMENU = (REPO / 'inc/postgresql_submenu.inc').read_text()
ADMIN = (REPO / 'inc/psqladmin.inc').read_text()
CONFIGURE = (REPO / 'inc/php_configure.inc').read_text()
LOCK = (REPO / 'tools/php-libs-versionlock.sh').read_text()
DMOTD = (REPO / 'config/motd/dmotd.sh').read_text()
MAIN = (REPO / 'centmin.sh').read_text()
CLI = (REPO / 'centmin-cli.sh').read_text()
EXAMPLE = (REPO / 'example/custom_config.inc').read_text()
failed = 0


def check(name, got, want=True):
    global failed
    failed += got != want
    print(f'ok    {name}' if got == want else f'FAIL  {name}: expected {want!r}, got {got!r}')


def bash(script):
    p = subprocess.run(['bash', '-c', script], capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout + p.stderr


def function(text, name):
    return re.search(rf'^{name}\(\) {{\n.*?^}}\n', text, re.M | re.S).group(0)


STUBS = r'''
event() { echo "$*" >> "$EVENTS"; }
ldconfig() { event "ldconfig $(cat "$ROOT/ld.so.conf.d/00-libpq5.conf")"; }
fakednf() { event "dnf $*"; [[ -z "$FAIL" || "$*" != *"$FAIL"* ]]; }
wget() { event "wget $*"; }
runuser() { echo 1; }
rpm() { [[ "$1" != -q || " $RPMS " = *" $2 "* ]]; }
systemctl() {
  event "systemctl $*"
  [[ "$1" != is-active ]] || [[ " $ACTIVE " = *" ${*: -1} "* || ( "${*: -1}" = 'postgresql*' && -n "$ACTIVE" ) ]]
}
YUMDNFBIN=fakednf DIR_TMP=$ROOT CENTOS_NINE=9 POSTGRESQL_SERVER=y POSTGRESQL_BRANCHVER=18
'''


def install(setup='', clusters=(), other=False):
    """Run postgresqlinstall below a temporary root. Returns rc, output, commands."""
    with tempfile.TemporaryDirectory(prefix='cmm-pgsql-test-') as root:
        for v in clusters:
            d = Path(root, 'pgsql', v, 'data')
            d.mkdir(parents=True)
            (d / 'PG_VERSION').write_text(v)
        if other:
            Path(root, 'pgsql/data').mkdir(parents=True)
            Path(root, 'pgsql/data/PG_VERSION').write_text('13')
        code = INSTALL.replace('/var/lib/pgsql', f'{root}/pgsql').replace('/etc/', f'{root}/').replace('/usr/pgsql-', f'{root}/usr/pgsql-').replace('/usr/local/', f'{root}/local/')
        Path(root, 'ld.so.conf.d').mkdir()
        # initdb of the PGDG package
        for v in ('16', '17', '18', '19'):
            setup_bin = Path(root, f'usr/pgsql-{v}/bin/postgresql-{v}-setup')
            setup_bin.parent.mkdir(parents=True)
            setup_bin.write_text(f'#!/bin/bash\necho "initdb {v} $PGSETUP_INITDB_OPTIONS" >> {root}/events\n'
                                 f'mkdir -p {root}/pgsql/{v}/data; echo {v} > {root}/pgsql/{v}/data/PG_VERSION\n'
                                 f"printf '1\\n\\n\\n5432\\n/run\\n' > {root}/pgsql/{v}/data/postmaster.pid\n")
            setup_bin.chmod(0o755)
        events = Path(root, 'events')
        events.touch()
        rc, out = bash(f'ROOT={root} EVENTS={events}\n{STUBS}\n{code}\n{setup}\npostgresqlinstall')
        return rc, out, events.read_text()


def creates_server(events):
    return bool(re.search(r'-server|initdb|systemctl (enable|start)', events))


# a server is only created on a host without PostgreSQL data
rc, out, ev = install()
check('clean host: creates 18', (rc, 'initdb 18 --encoding=UTF8' in ev, 'systemctl enable --now postgresql-18' in ev), (0, True, True))
check('clean host: libpq of libpq5 comes before that of the server', bool(re.search(r'ldconfig \S+/local/lib/libpq5\n', ev)))
check('clean host: PHP files come first', ev.index('install libpq5-devel') < ev.index('postgresql18-server'))
for name, kw in {
    'host with 17 data, default 18': dict(clusters=['17']),
    'host with 17 data, service running': dict(clusters=['17'], setup='ACTIVE=postgresql-17'),
    'upgraded to 18, custom_config.inc still says 17': dict(clusters=['18'], setup='POSTGRESQL_BRANCHVER=17'),
    'PHP slot build': dict(setup='CMM_PHP_SLOT=83'),
    'unattended build': dict(setup='CMM_AUTOUPDATE_RUN=y'),
    "POSTGRESQL_SERVER='n'": dict(setup='POSTGRESQL_SERVER=n'),
    'AppStream server data': dict(other=True),
    'running server with its data elsewhere': dict(setup='ACTIVE=postgresql-16'),
}.items():
    rc, out, ev = install(**kw)
    check(f'{name}: no server, but the PHP files', (rc, creates_server(ev), 'install libpq5-devel' in ev), (0, False, True))

for v in ('16', '17', '19'):
    rc, out, ev = install(f'POSTGRESQL_BRANCHVER={v}')
    check(f'new server {v}', (rc, f'initdb {v}' in ev, ('--data-checksums' in ev)), (0, True, v in ('16', '17')))
for v, extra in (('14', ''), ('15', ''), ('9.6', ''), ('', ''), ('19', 'CENTOS_NINE= CENTOS_EIGHT=8')):
    rc, out, ev = install(f'POSTGRESQL_BRANCHVER={v}; {extra}')
    check(f'new server {v!r} {extra} is refused', (rc, creates_server(ev), 'Error:' in out), (1, False, True))
for step in ('install libpq5-devel', 'postgresql18-server'):
    rc, out, ev = install(f'FAIL="{step}"')
    check(f'dnf fails at {step}', (rc, 'initdb' in ev, 'Error:' in out), (1, False, True))
check('EL7 is refused', install('CENTOS_NINE=')[0], 1)
check('PDOPGSQL_PHPVER=17 installs that devel package', ['install postgresql17-devel' in (ev := install('PDOPGSQL_PHPVER=17')[2]), 'ldconfig' in ev], [True, False])
check('libpq-devel of AppStream is replaced', 'swap libpq-devel libpq5-devel' in install('RPMS=libpq-devel')[2])
rc, out, ev = install(clusters=['17', '18'])
check('two stopped versions: no start command', ('None of them is running' in out, 'systemctl enable' in out), (True, False))
check('one stopped version: start command', 'systemctl enable --now postgresql-17' in install(clusters=['17'])[1])
check('data moved by a systemd override: no server', creates_server(install('mkdir -p $ROOT/systemd/system/postgresql-17.service.d; echo Environment=PGDATA=/srv > $ROOT/systemd/system/postgresql-17.service.d/a.conf')[2]), False)

# PHP configure stops without pg_config and otherwise points at it
block = re.search(r'^  if \[\[ "\$POSTGRESQL" = \[yY\] \]\]; then\n.*?^  fi\n', CONFIGURE, re.M | re.S).group(0)
with tempfile.TemporaryDirectory(prefix='cmm-pgsql-test-') as root:
    run = lambda v: bash('postgresqlinstall() { return 1; }; POSTGRESQL=y PDOPGSQL_PHPVER=%s\nf() {\n%s\n}\nf; echo "$? $PDOPGSQL_OPT"' % (v, block.replace('"/usr${', f'"{root}/usr${{')))[1].splitlines()[-1]
    check('PHP configure without pg_config stops', run(''), '1 ')
    for d in ('usr/bin', 'usr/pgsql-17/bin'):
        Path(root, d).mkdir(parents=True)
        Path(root, d, 'pg_config').touch(0o755)
    check('PHP configure uses /usr', run(''), f'0  --with-pgsql={root}/usr --with-pdo-pgsql={root}/usr')
    check('PHP configure uses a set version', run('17'), f'0  --with-pgsql={root}/usr/pgsql-17 --with-pdo-pgsql={root}/usr/pgsql-17')

# database servers must keep getting updates, other PHP libraries stay locked
rc, out = bash(r'''php_libs() { echo /usr/pgsql-18/lib/libpq.so.5; echo /usr/lib64/libzip.so.5; }
rpm_file_record() { case $2 in *libpq*) echo postgresql18.src.rpm ;; *) echo libzip.src.rpm ;; esac; }
rpm() { printf '%s\t%s\n' postgresql18.src.rpm postgresql18-libs postgresql18.src.rpm postgresql18-server postgresql18.src.rpm postgresql18 libzip.src.rpm libzip libzip.src.rpm postgresql_autodoc other.src.rpm bash; }
non_base() { printf '%s\n' "$@"; }
''' + function(LOCK, 'linked_packages') + function(LOCK, 'candidate_packages') + 'candidate_packages')
check('lock skips PostgreSQL packages', out.split(), ['libzip', 'postgresql_autodoc'])
update = function(LOCK, 'do_update')
rc, out = bash('''adopt_stranded() { :; }; base_origin() { :; }; block_names() { printf '%s\\n' libzip postgresql18-libs postgresql18-server; }
''' + update[:update.index('    names=$(with_siblings')] + 'echo "left: $names"\n)\n}\ndo_update')
check('update releases PostgreSQL locks of older versions', ('left: libzip' in out, 'postgresql18-libs postgresql18-server' in out), (True, True))
rc, out = bash('''adopt_stranded() { :; }; base_origin() { printf '%s\\n' python3-libselinux postgresql18-libs; }; block_names() { printf '%s\\n' libzip python3-libselinux postgresql18-libs postgresql18-server; }
''' + update[:update.index('    names=$(with_siblings')] + 'echo "left: $names"\n)\n}\ndo_update')
check('update names PostgreSQL and OS vendor locks apart', out.splitlines(), [
    'php-libs-versionlock: unlocking OS vendor or local rpm packages: python3-libselinux',
    'php-libs-versionlock: unlocking PostgreSQL packages so they get updates: postgresql18-libs postgresql18-server',
    'left: libzip'])
check('nothing to release prints nothing', bash('adopt_stranded() { :; }; base_origin() { :; }; block_names() { echo libzip; }\n' + update[:update.index('    names=$(with_siblings')] + ')\n}\ndo_update'), (0, ''))

# one version list, no exported connection settings, SQL never built from input
for name, text in (('postgresql.inc', INSTALL), ('postgresql_submenu.inc', SUBMENU), ('psqladmin.inc', ADMIN)):
    check(f'{name}: no second version list', re.findall(r'for \w+ in [0-9]', text), [])
    check(f'{name}: no exported PG variables', re.findall(r'export PG(?!PASSWORD)\w+', text), [])
check('one version list', INSTALL.count("PGSQL_KNOWN='"), 1)
check('no name or password inside SQL', re.findall(r'(?:ROLE|DATABASE|PASSWORD|OWNER) \\?["\']?\$', ADMIN), [])

# the login warning and the status screen agree on what a trust rule is
pattern = re.findall(r"grep -qsE '(\^[^']*trust[^']*)'", DMOTD) + re.findall(r"grep -qsE '(\^[^']*trust[^']*)'", SUBMENU)
check('same trust pattern in dmotd.sh and the status screen', len(pattern) == 2 and pattern[0] == pattern[1])
for line, want in {
    'local   all             all                                     trust': 0,
    'host    all             all             127.0.0.1/32            trust  # local': 0,
    '  hostssl all all ::1/128\ttrust': 0,
    '# local all all trust': 1,
    'local all all peer # not trust': 1,
    'local all all scram-sha-256': 1,
}.items():
    check(f'trust rule: {line.strip()}', subprocess.run(['grep', '-qsE', pattern[0]], input=line, text=True).returncode, want)

# the login warning says how to turn menu 8 on when it is off
notice = 'grep() { return 0; }; cecho() { echo "$1"; }; _dmotd_push_status() { echo "$2"; }; DMOTD_PGSQLTRUSTCHECK=y\n' + function(DMOTD, 'pgsql_trust_check')
for menu, want in (("POSTGRESQL_MENU='y'", False), ("POSTGRESQL_MENU='n'", True), ('unset POSTGRESQL_MENU', True)):
    for compact in 'yn':
        rc, out = bash(f'{notice}{menu}; _DMOTD_COMPACT_EFFECTIVE={compact}; pgsql_trust_check')
        check(f'login warning, compact {compact}, {menu}', ('menu 8 option 3' in out, "set POSTGRESQL_MENU='y' in" in out), (True, want))

# an action run twice in one centmin.sh session keeps both logs
for name, text, keys, log in (
    ('postgresql_submenu', SUBMENU, '1 1 5', 'install'),
    ('postgresql_upgrade_menu', SUBMENU, '3 3 4', 'remove_old'),
    ('pgsql_admin_menu', ADMIN, '1 1 2 2 3 3 4 4 5 5 6 6 7 7 8', 'create_role_db add_db change_password delete_role list_grants list_all delete_db'),
):
    with tempfile.TemporaryDirectory(prefix='cmm-pgsql-test-') as root:
        rc, out = bash(f'''CENTMINLOGDIR={root}/logs SCRIPT_VERSION=1 DT=start; mkdir {root}/logs
clear() {{ :; }}; cecho() {{ :; }}; centminlog() {{ :; }}; pgsql_running() {{ :; }}
date() {{ echo x >> {root}/n; awk 'END {{print NR}}' {root}/n; }}
postgresqlinstall() {{ echo ran; }}; pgsql_remove_old() {{ echo ran; }}; pgsql_confirm_and_execute() {{ echo ran; }}
{function(text, name)}
{name} <<< $'{keys.replace(' ', chr(92) + 'n')}' ''')
        logs = [re.sub(r'^centminmod_1_\d+_postgresql_|\.log$', '', f.name) for f in Path(root, 'logs').iterdir() if f.read_text() == 'ran\n']
        check(f'{name}: each action has its own log', sorted(logs), sorted(log.split() * 2))

# settings and menu switch exist in both scripts and in the example file
for name in ('POSTGRESQL', 'POSTGRESQL_SERVER', 'POSTGRESQL_BRANCHVER', 'PDOPGSQL_PHPVER'):
    values = [re.findall(rf"^{'#' if text is EXAMPLE else ''}{name}='([^']*)'", text, re.M) for text in (MAIN, CLI, EXAMPLE)]
    check(f'{name} is the same everywhere', len(values[0]) == 1 and values[0] == values[1] == values[2])
menu = MAIN.split('        8|postgresqlmenu)\n', 1)[1].split('        ;;\n', 1)[0]
check('centmin-cli.sh postgresqlmenu has the switch and log of menu 8', CLI.split('\n        postgresqlmenu)\n', 1)[1].startswith(menu))

raise SystemExit(bool(failed))
