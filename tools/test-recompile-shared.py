#!/usr/bin/env python3
"""Run actual shell functions with temporary archives, locklists and command mocks."""
import io
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time

REPO = pathlib.Path(__file__).resolve().parents[1]


def run(code, work, expected=0):
    env = {key: os.environ[key] for key in ('PATH', 'TMPDIR') if key in os.environ}
    env['LC_ALL'] = 'C'
    result = subprocess.run(['bash', '-c', code], cwd=work, env=env, text=True, capture_output=True)
    assert result.returncode == expected, (result.returncode, result.stdout, result.stderr)
    return result


def function(source, name):
    start = source.index(name + '() {')
    end = re.search(r'^}(?:[ \t]*#[^\n]*)?$', source[start:], re.M)
    return source[start:start + end.end()]


with tempfile.TemporaryDirectory(prefix='centmin-shared-') as directory:
    work = pathlib.Path(directory)
    startup = work / 'bash-env.sh'
    marker = work / 'startup-marker'
    startup.write_text('touch ' + shlex.quote(str(marker)) + '\n')
    inherited = os.environ.get('BASH_ENV')
    try:
        os.environ['BASH_ENV'] = str(startup)
        run('[[ -z ${BASH_ENV+x} ]]', work)
        assert not marker.exists()
    finally:
        if inherited is None:
            os.environ.pop('BASH_ENV', None)
        else:
            os.environ['BASH_ENV'] = inherited
    src = work / 'src'
    nginx = src / 'nginx-1.31.6'
    (nginx / 'src/core').mkdir(parents=True)
    (nginx / 'src/http').mkdir(parents=True)
    (nginx / 'src/core/nginx.h').write_text('#define nginx_version  1031006\n')
    (nginx / 'src/http/ngx_http_script.h').write_text('ngx_http_script_complex_value_end_code\n')
    patchdir = work / 'patches/ngx-devel-kit'
    patchdir.mkdir(parents=True)
    (patchdir / 'ndk-nginx-complex-value-end.patch').touch()
    with tarfile.open(src / 'ndk.tar.gz', 'w:gz') as archive:
        member = tarfile.TarInfo('ndk-0.3.4/')
        member.type = tarfile.DIRTYPE
        member.mode = 0o755
        archive.addfile(member)
        data = b'unpatched ndk\n'
        member = tarfile.TarInfo('ndk-0.3.4/src/ndk_rewrite.c')
        member.size = len(data)
        archive.addfile(member, io.BytesIO(data))
    nginx_source = (REPO / 'inc/nginx_patch.inc').read_text()
    # Relocate historical helpers, but test NDK's actual DIR_TMP handling intact.
    nginx_functions = nginx_source.replace('/svr-setup', str(src)) + '\n' + function(nginx_source, 'ngx_develkit_patch')
    helpers = ['ngx_renegotiate_patch', 'ngx_maxprotocol_patch', 'ngx_upstreamcheck_patch',
               'ngx_gzip_multi_status_patch', 'ngx_hpack_patch', 'iouring_patch',
               'ocsp_ttl_override', 'ngx_srcache_patch', 'ngx_headers_more_patch',
               'aws_lc_patch', 'http2_shutdown_fix_patch']
    setup = nginx_functions + '\n' + '\n'.join(name + '() { :; }' for name in helpers) + f'''
DIR_TMP={shlex.quote(str(src))}
CUR_DIR={shlex.quote(str(work))}
CENTMINLOGDIR={shlex.quote(str(work))}
DT=test ngver=1.31.6 NGX_DEVELKITLINKFILE=ndk.tar.gz NGINXPATCH_DELAY=0
NGINX_HTTP2=n NGINX_SPDYPATCHED=n NGINX_DYNAMICTLS=n OPENSSL_VERSION=3.5.0 ipv_forceopt=4
cecho() {{ :; }}
'''
    sentinel = src / 'keep-cache'
    sentinel.touch()
    run(setup + '\nrm() { echo UNEXPECTED_DELETE; return 99; }; tar() { return 2; }; ngx_develkit_patch', work, 2)
    assert sentinel.exists()
    for unsafe in ('', './', '../ndk/', '/ndk/', 'ndk'):
        result = run(setup + '\nrm() { echo UNEXPECTED_DELETE; return 99; }; '
                     'tar() { printf "%s\\n" ' + shlex.quote(unsafe) + '; }; ngx_develkit_patch', work, 1)
        assert 'UNEXPECTED_DELETE' not in result.stdout
    run(setup + '\ntar() { if [[ "$1" = -tzf ]]; then command tar "$@"; else return 73; fi; }; ngx_develkit_patch', work, 73)
    result = run(setup + '''
patch() { echo PATCH_FAILURE; return 72; }
aws_lc_patch() { echo UNEXPECTED_CONTINUATION; }
patchnginx
''', work, 72)
    assert 'PATCH_FAILURE' in result.stdout and 'UNEXPECTED_CONTINUATION' not in result.stdout
    run(setup + '\npatch() { return 0; }; patchnginx', work)
    run(setup + '\npatch() { return 0; }; tee() { cat >/dev/null; return 74; }; patchnginx', work, 74)
    for root_cache in ('/', '/private/tmp/../..'):
        result = run(setup + '\nDIR_TMP=' + shlex.quote(root_cache)
                     + '; rm() { echo UNEXPECTED_DELETE; return 99; }; ngx_develkit_patch', work, 1)
        assert 'UNEXPECTED_DELETE' not in result.stdout
    header = nginx / 'src/http/ngx_http_script.h'
    header.unlink()
    result = run(setup + '\nrm() { echo UNEXPECTED_DELETE; return 99; }; ngx_develkit_patch', work, 1)
    assert 'UNEXPECTED_DELETE' not in result.stdout and 'readable nginx source headers' in result.stdout
    # The same source probe disables patching on older nginx.
    (nginx / 'src/http/ngx_http_script.h').write_text('old nginx\n')
    run(setup + '\npatch() { return 72; }; patchnginx', work)
    free = src / 'freenginx-1.30.1'
    (free / 'src/core').mkdir(parents=True)
    (free / 'src/http').mkdir(parents=True)
    (free / 'src/core/nginx.h').write_text('#define nginx_version  1030001\n')
    (free / 'src/http/ngx_http_script.h').write_text('old freenginx\n')
    run(setup + '\nngver=; FREENGINX_INSTALL=y; FREENGINX_VERSION=1.30.1; NGINX_VERSION=1.31.6; patch() { return 72; }; ngx_develkit_patch', work)
    # Exercise both existing download gates with wget recording its arguments.
    (nginx / 'src/core/nginx.h').write_text('#define nginx_version  1011004\n')
    for spdy, tls in (('y', 'n'), ('n', 'y')):
        result = run(setup + f'''
NGINX_SPDYPATCHED={spdy} NGINX_DYNAMICTLS={tls}
ngx_dynamic_tls_message() {{ :; }}
curl() {{ echo 'HTTP/1.1 200'; }}
wget() {{ echo WGET "$@"; }}
patchnginx
''', work)
        assert 'WGET -4v https://' in result.stdout and '--no-check-certificate' not in result.stdout
    print('PASS: NDK listing/path/extraction guards, patch and tee failures, feature probe and TLS gates')

    lock_functions = (REPO / 'tools/php-libs-versionlock.sh').read_text().split('if [[ "$1" != \'check\'')[0]
    lockfile = work / 'locks.list'
    lockconf = work / 'versionlock.conf'
    lockconf.write_text('locklist=' + str(lockfile) + '\n')
    original = ('# foreign comment\nuser-package-0:9.0-1.*\n'
                '# centminmod php-libs-versionlock begin\n'
                'libavif-0:0.11-1.*\nlibavif-devel-0:0.11-1.*\n'
                '# centminmod php-libs-versionlock end\n')
    # The script is Linux-only; use GNU cp installed as gcp on macOS.
    cp = shutil.which('gcp') or shutil.which('cp')
    lock_setup = lock_functions + f'''
LOCK_CONF={shlex.quote(str(lockconf))}
cp() {{ command {shlex.quote(cp)} "$@"; }}
rpm() {{ [[ "$1" = -qa ]] && {{ printf 'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibavif-devel\\n'; return 0; }}; shift 3; for name in "$@"; do printf '%s-0:%s-1.*\\n' "$name" "$INSTALLED_VERSION"; done; }}
INSTALLED_VERSION=0.11
dnf_plugin_paths() {{ echo /etc/dnf/plugins; }}
php_libs() {{ :; }}
source_repos() {{ :; }}
base_origin() {{ :; }}
'''
    for status in (0, 42):
        for version in ('0.11', '1.1'):
            lockfile.write_text(original)
            lockfile.chmod(0o640)
            run(lock_setup + f'\ndnf() {{ INSTALLED_VERSION={version}; return {status}; }}; do_update', work, status)
            locked = lockfile.read_text()
            assert locked.startswith('# foreign comment\nuser-package-0:9.0-1.*\n')
            assert f'libavif-0:{version}-1.*\n' in locked and f'libavif-devel-0:{version}-1.*\n' in locked
            assert lockfile.stat().st_mode & 0o777 == 0o640
    for command in ('mktemp', 'awk', 'rpm', 'cp', 'mv'):
        lockfile.write_text(original)
        modified = lockfile.stat().st_mtime_ns
        mock = f'{command}() {{ return 76; }}'
        if command == 'awk':
            mock = 'awk() { if [[ "$1" = -F= ]]; then command awk "$@"; else return 76; fi; }'
        run(lock_setup + '\n' + mock + '; write_block libavif', work, 76)
        assert lockfile.read_text() == original, command
        assert lockfile.stat().st_mtime_ns == modified, command
        assert not list(work.glob('locks.list.??????')), command
    lockfile.unlink()
    run(lock_setup + '\ntouch() { return 76; }; write_block libavif', work, 76)
    assert not lockfile.exists()
    lockfile.write_text(original)
    run(lock_setup + '\necho() { [[ "$1" = "$LOCK_END" ]] && return 76; builtin echo "$@"; }; write_block libavif', work, 76)
    assert lockfile.read_text() == original
    for action in ('do_lock', 'do_unlock', 'do_update'):
        lockfile.write_text(original)
        result = run(lock_setup + '''
ensure_plugin() { return 0; }; do_check() { return 0; }; collect_packages() { echo libavif; }
write_block() { return 76; }; dnf() { echo UNEXPECTED_UPDATE; }
''' + action, work, 76)
        assert 'UNEXPECTED_UPDATE' not in result.stdout
    for status, expected in ((0, 76), (42, 42)):
        lockfile.write_text(original)
        calls = work / 'rpm-query-count'
        calls.write_text('0')
        result = run(lock_setup + f'''
dnf() {{ return {status}; }}
rpm() {{ [[ "$1" = -qa ]] && {{ printf 'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibavif-devel\\n'; return 0; }}; count=$(cat {shlex.quote(str(calls))}); count=$((count + 1)); echo "$count" > {shlex.quote(str(calls))}; [[ "$count" -gt 1 ]] && return 76; shift 3; for name in "$@"; do printf '%s-0:%s-1.*\\n' "$name" "$INSTALLED_VERSION"; done; }}
do_update
''', work, expected)
        assert 'failed to restore PHP library version locks' in result.stderr
        assert lockfile.read_text().startswith('# foreign comment\nuser-package-0:9.0-1.*\n')
        assert 'libavif-0:0.11-1.*\n' in lockfile.read_text()
    target = work / 'lock-target'
    lockfile.unlink()
    target.write_text(original)
    target.chmod(0o640)
    lockfile.symlink_to(target)
    run(lock_setup + '\nwrite_block libavif', work)
    assert lockfile.is_symlink() and target.stat().st_mode & 0o777 == 0o640
    assert 'libavif-0:0.11-1.*\n' in target.read_text()
    print('PASS: successful/failed/partial DNF relock, foreign locks, writer errors and symlink/mode preservation')

    ledger = pathlib.Path(str(lockfile) + '.centminmod-php-libs-owned')
    foreign = 'user-package-0:9.0-1.*\nImageMagick-0:7-1.*\n'
    records = lambda version: f'libavif-0:{version}-1.*\nlibavif-devel-0:{version}-1.*\n'
    collector_setup = lock_setup + '''
do_check() { return 0; }
php_libs() { echo /test/libavif.so; }
base_repos() { echo baseos; }
rpm() {
  case "$1" in
    -qf) echo libavif.src.rpm ;;
    -qa) printf 'libavif.src.rpm\tlibavif\nlibavif.src.rpm\tlibavif-devel\n' ;;
    -q) shift 3; for name in "$@"; do printf '%s-0:%s-1.*\\n' "$name" "$INSTALLED_VERSION"; done ;;
  esac
}
dnf() {
  [[ "$1" = -y ]] && { INSTALLED_VERSION=1.1; return 0; }
  printf 'libavif\tepel\nlibavif-devel\tepel\n'
}
'''

    def seed_locks():
        ledger.unlink(missing_ok=True)
        lockfile.write_text(foreign + original[original.index('# centminmod php-libs-versionlock begin'):])
        run(collector_setup + '\nwrite_block libavif libavif-devel', work)

    def strip_comments():
        # DNF's delete command retains parsed entries and drops every comment.
        lockfile.write_text(''.join(line + '\n' for line in lockfile.read_text().splitlines() if line and not line.startswith('#')))

    seed_locks()
    assert ledger.read_text() == records('0.11') and not pathlib.Path(str(target) + '.centminmod-php-libs-owned').exists()
    strip_comments()
    run(collector_setup + '\ndo_lock; do_update', work)
    assert ledger.read_text() == records('1.1') and lockfile.read_text().startswith(foreign)
    strip_comments()
    result = run(collector_setup + '\nblock_names; do_unlock', work)
    assert 'libavif\nlibavif-devel\n' in result.stdout and lockfile.read_text() == foreign

    seed_locks()
    strip_comments()
    different = 'libavif-0:9-1.*\n'
    lockfile.write_text(lockfile.read_text() + different)
    run(collector_setup + '\nwrite_block libavif libavif-devel; do_unlock', work)
    assert lockfile.read_text() == foreign + different

    seed_locks()
    collision = 'libavif-0:1.1-1.*\n'
    lockfile.write_text(lockfile.read_text() + collision)
    run(collector_setup + '\ndo_update', work)
    assert collision not in ledger.read_text() and lockfile.read_text().count(collision) == 1
    strip_comments()
    run(collector_setup + '\ndo_unlock', work)
    assert lockfile.read_text() == foreign + collision

    # Lists stripped before the ledger existed: bare pins of the installed
    # version of a PHP-linked package are adopted once; dnf-added pins, other
    # versions and packages other menu options lock stay foreign.
    ledger.unlink()
    lockfile.write_text(foreign + records('0.11'))
    result = run(collector_setup + '\ndo_status', work)
    assert 'next menu 5 run adopts: libavif libavif-devel' in result.stdout and not ledger.exists()
    # the entries it adopts are not foreign pins blocking their own family
    assert 'cannot update' not in result.stdout, result.stdout
    run(collector_setup + '\ndo_lock; do_unlock', work)
    assert lockfile.read_text() == foreign and ledger.read_text() == ''
    ledger.unlink()
    lockfile.write_text(foreign + records('0.11'))
    result = run(collector_setup + '\ndo_update', work)
    assert 'adopted unmarked locks: libavif libavif-devel' in result.stdout
    assert ledger.read_text() == records('1.1') and lockfile.read_text().startswith(foreign)
    user_pins = '\n# Added lock on Wed Oct 28 03:00:13 2026\nlibavif-0:0.11-1.*\n'
    for stranded in (user_pins, 'libavif-0:0.9-1.*\n', '!libavif-0:0.11-1.*\n'):
        ledger.unlink(missing_ok=True)
        lockfile.write_text(foreign + stranded)
        result = run(collector_setup + '\nadoptable_entries', work)
        assert result.stdout == '', stranded
    ledger.unlink(missing_ok=True)
    lockfile.write_text('libc-client-0:0.11-1.*\n' + records('0.11'))
    result = run(collector_setup + '''
rpm() {
  case "$1" in
    -qf) echo libavif.src.rpm ;;
    -qa) printf 'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibc-client\\n' ;;
    -q) shift 3; for name in "$@"; do printf '%s-0:%s-1.*\\n' "$name" "$INSTALLED_VERSION"; done ;;
  esac
}
dnf() { printf 'libavif\\tepel\\nlibc-client\\tremi\\n'; }
adoptable_entries''', work)
    assert result.stdout == 'libavif-0:0.11-1.*\n'
    lockfile.write_text(records('0.11'))
    ledger.write_text('')
    result = run(collector_setup + '\nadoptable_entries', work)
    assert result.stdout == ''

    # The menu 24 yum update notice passes notice the updates its yum update
    # leaves alone: this script's locks (ledger, markers or unmarked entries
    # the next run adopts) are menu 5's; other locks are named apart.
    menu5_hint = '  run centmin.sh menu option 5 to update these version locked libraries\n  and rebuild PHP against them, yum update leaves them alone:\n'
    outside = '  version locked outside centmin.sh menu 5, yum update leaves them alone:\n'
    seed_locks()
    for strip in (False, True, 'no ledger'):
        if strip:
            strip_comments()
        if strip == 'no ledger':
            ledger.unlink()
        result = run(collector_setup + '\ndo_notice libavif kernel libavif', work)
        assert result.stdout == menu5_hint + '    libavif\n\n' + outside + '    kernel\n', (strip, result.stdout)
    assert not ledger.exists()
    result = run(collector_setup + '\ndo_notice', work)
    assert result.stdout == ''
    # A foreign pin on a sibling (the forum user's libaom beside owned aom):
    # the owned package gets the delete command, not the menu 5 hint, and the
    # pinned siblings are not listed again; libc-client gets its reason: on
    # EL8+ an old installer pin menu 5 can take over, on EL7 a deliberate pin.
    seed_locks()
    lockfile.write_text(lockfile.read_text() + '\n# Added lock on Fri Nov 20 01:02:03 2026\nlibavif-tools-0:0.11-1.*\nlibc-client-0:2007f-33.el9.remi.*\n')
    family = '\nrpm() { [[ "$1" = -qa ]] && { printf \'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibavif-devel\\nlibavif.src.rpm\\tlibavif-tools\\nuw-imap.src.rpm\\tlibc-client\\n\'; return 0; }; return 0; }'
    result = run(collector_setup + family + '; do_notice libavif libavif-tools libc-client uw-imap-devel', work)
    assert result.stdout == (
        '  warning: centmin.sh menu 5 cannot update libavif: packages built from the same source rpm have version locks menu 5 does not own:\n'
        '    libavif-tools-0:0.11-1.*\n'
        '    dnf can only update them together. Unless you added these locks on purpose, remove them and rerun centmin.sh menu 5:\n'
        "    dnf versionlock delete 'libavif-tools-0:0.11-1.*'\n\n"
        + outside + '    libc-client uw-imap-devel\n'
        '  older Centmin Mod installs lock libc-client and uw-imap-devel for the PHP imap\n'
        '  extension. For centmin.sh menu 5 to lock and update them instead, run:\n'
        '    dnf versionlock delete libc-client uw-imap-devel\n'), result.stdout
    result = run(collector_setup + family + '; do_notice libavif-devel libavif', work)
    assert 'menu 5 cannot update libavif libavif-devel:' in result.stdout and 'menu option 5' not in result.stdout
    assert outside not in result.stdout
    for failing in ('block_names', 'adoptable_entries', 'foreign_family_locks'):
        result = run(collector_setup + family + f'; {failing}() {{ return 73; }}; do_notice libavif kernel', work, 73)
        assert result.stdout == '', failing
    # notice also runs where the dnf lock list does not exist (EL7).
    full_lock_script = (REPO / 'tools/php-libs-versionlock.sh').read_text()
    dispatch = full_lock_script[full_lock_script.index('if [[ "$1" != \'check\''):]
    result = run(lock_setup + f'\nLOCK_CONF={shlex.quote(str(work / "no-such.conf"))}; rpm() {{ [[ "$1" = -E ]] && echo 7; return 0; }}; set -- notice libc-client\n' + dispatch, work)
    assert result.stdout == outside + '    libc-client\n  Centmin Mod locks libc-client and uw-imap-devel on purpose for the PHP imap extension\n', result.stdout
    # The installers leave the libc-client/uw-imap-devel locks to this script on
    # EL8+, so menu 5 owns and updates them; the EL7 lock stays.
    # fd 3: the old EL8/EL9 lock sent its output to /dev/null
    installer_stubs = 'exec 3>&1; yum() { echo "yum $*" >&3; }; dnf() { echo "dnf $*" >&3; }; wget() { :; }; rpm() { echo libc-client-2007f-16.el7.x86_64; }\n'
    for installer in ('installer.sh', 'installer-el10.sh'):
        libc_fix = function((REPO / installer).read_text(), 'libc_fix')
        for el in (7, 8, 9, 10):
            versions = f'CENTOS_SEVEN={7 if el == 7 else 0} CENTOS_EIGHT={8 if el == 8 else 0} CENTOS_NINE={9 if el == 9 else 0} CENTOS_TEN={10 if el == 10 else 0}\n'
            result = run(installer_stubs + versions + libc_fix + '\nlibc_fix', work)
            locks = re.findall(r'^(?:yum|dnf) versionlock (?:add )?libc-client.*$', result.stdout, re.M)
            if el == 7:
                assert locks == ['yum versionlock libc-client uw-imap-devel'], (installer, el, result.stdout)
                continue
            assert locks == [], (installer, el, result.stdout)
            if el in (8, 9):
                assert re.search(r'^yum -y install .*libc-client uw-imap-devel$', result.stdout, re.M), (installer, el, result.stdout)

    # The notice itself: dnf list ignores version locks, so the packages its
    # list shows that check-update, run with the printed yum update options,
    # leaves out are the held ones. Wrapped lines, headers and check-update's
    # obsoletes section are not packages.
    cpcheck = (REPO / 'inc/cpcheck.inc').read_text()
    held_fn = function(cpcheck, 'yum_updates_held')
    updates = work / 'updates.txt'
    updates.write_text('Available Upgrades\nlibavif.x86_64  1.1-1.el9  epel\nkernel.x86_64  5.14-1  baseos\n'
                       'svt-av1-devel-docs.noarch\n                     2.3.0-4.el9    epel\ntzdata.noarch  2026a-1  baseos\n')
    free = '\nkernel.x86_64  5.14-1  baseos\nObsoleting Packages\nnewpkg.x86_64  1-1  epel\n    tzdata.noarch  2025a-1  @System\n'
    result = run(held_fn + f'\nyum_updates_held {shlex.quote(str(updates))} {shlex.quote(free)}', work)
    assert result.stdout == 'libavif svt-av1-devel-docs tzdata', result.stdout
    result = run(held_fn + f'\nyum_updates_held {shlex.quote(str(updates))} ""', work)
    assert result.stdout == 'libavif kernel svt-av1-devel-docs tzdata', result.stdout

    # yumupdatechecker end to end: the yum update it prints and the check-update
    # that decides what is held use the same options; when every listed update
    # is held it says yum update has nothing to install. LIST/FREE: list and
    # check-update output; FREE_STATUS: check-update exit status.
    scriptdir = work / 'scriptdir'
    (scriptdir / 'tools').mkdir(parents=True)
    notice_stub = scriptdir / 'tools/php-libs-versionlock.sh'
    pluginconf = work / 'pluginconf-versionlock.conf'
    pluginconf.touch()
    remirepo = work / 'remi.repo'
    remirepo.touch()
    checker = (function(cpcheck, 'yumupdatechecker')
               .replace('/root/centminlogs', str(work))
               .replace('/etc/yum/pluginconf.d/versionlock.conf', str(pluginconf))
               .replace('/etc/yum.repos.d/remi.repo', str(remirepo))
               .replace('/usr/bin/yum', 'yum'))
    checker_setup = held_fn + '\n' + checker + f'''
INITIALINSTALL=n MENUEXIT_ALWAYS_YUMCHECK=y CENTOS_NINE=9 DT=test
SCRIPT_DIR={shlex.quote(str(scriptdir))}
hostname() {{ echo host.example; }}
date() {{ echo 0; }}
bc() {{ echo 0; }}
LIST=$'Available Upgrades\\nkernel.x86_64  5.14-1  baseos\\nlibc-client.x86_64  2007f-34.el9.remi  remi\\nuw-imap-devel.x86_64  2007f-34.el9.remi  remi\\n'
FREE=$'kernel.x86_64  5.14-1  baseos\\n' FREE_STATUS=100
yum() {{
  case " $* " in
    *" list installed "*) return 1 ;;
    *" --disableplugin=priorities,versionlock "*" check-update "*) return 100 ;;
    # its stdout is captured: report the options on fd 3 (the test's stdout)
    *" check-update "*) local all="$*"; echo "CHECK_ARGS ${{all#-q check-update }}" >&3; printf '%s' "$FREE"; return "$FREE_STATUS" ;;
    *" list updates "*) printf '%s' "$LIST" ;;
  esac
}}
exec 3>&1
'''

    def checker_run(code, stub_status=0):
        notice_stub.write_text(f'#!/bin/bash\n[[ "$1" = notice ]] || exit 9\nshift\necho "  NOTICE $*"\nexit {stub_status}\n')
        return run(checker_setup + '\n' + code + '\nyumupdatechecker', work)

    def printed_update(stdout):
        return [line for line in stdout.splitlines() if line.startswith('  yum update ')]

    result = checker_run('')
    assert '  NOTICE libc-client uw-imap-devel\n' in result.stdout, result.stdout
    args = re.search(r'^CHECK_ARGS (.*)$', result.stdout, re.M).group(1)
    assert printed_update(result.stdout) == ['  yum update ' + args], result.stdout
    assert 'versionlock' not in args and '--enablerepo=remi' in args, args
    assert 'nothing to install' not in result.stdout
    # every listed update held: no yum update command to run
    result = checker_run("FREE='' FREE_STATUS=0")
    assert '  NOTICE kernel libc-client uw-imap-devel\n' in result.stdout, result.stdout
    assert printed_update(result.stdout) == ['  yum update has nothing to install: it leaves every update listed above alone'], result.stdout
    # ImageMagick held as well: menu 15, with no yum update to run after it
    result = checker_run("FREE='' FREE_STATUS=0 LIST+=$'ImageMagick.x86_64  1:6.9.13.60-1.el9.remi  remi\\n'")
    assert '  run centmin.sh menu option 15 to update imagick PHP ext\n' in result.stdout, result.stdout
    result = checker_run("LIST+=$'ImageMagick.x86_64  1:6.9.13.60-1.el9.remi  remi\\n'")
    assert '  run centmin.sh menu option 15 to update imagick PHP ext then run: \n' in result.stdout, result.stdout
    # a failed check-update: no held list, the command as before
    result = checker_run('FREE_STATUS=1')
    assert 'NOTICE' not in result.stdout and printed_update(result.stdout) == ['  yum update ' + args], result.stdout
    # nothing held: no notice call
    result = checker_run("FREE=\"$LIST\"")
    assert 'NOTICE' not in result.stdout and printed_update(result.stdout) == ['  yum update ' + args], result.stdout
    # a failed or empty notice still names the held packages
    fallback = '  version locked, yum update leaves them alone:\n    libc-client uw-imap-devel\n'
    result = checker_run('', 3)
    assert fallback in result.stdout and 'NOTICE' not in result.stdout, result.stdout
    notice_stub.write_text('#!/bin/bash\nexit 0\n')
    result = run(checker_setup + '\nyumupdatechecker', work)
    assert fallback in result.stdout, result.stdout
    print('PASS: stranded marker-less locks adopted once; dnf-added pins, other versions, exclusions and deny-listed packages stay foreign; update notice names held updates apart, with the menu 5 hint, foreign family delete command or owner; installers leave EL8+ libc-client locks to menu 5')
    for action in ('do_lock', 'do_list'):
        seed_locks()
        before = lockfile.read_bytes(), ledger.read_bytes()
        run(collector_setup + '\ndnf() { return 73; }; ' + action, work, 73)
        assert (lockfile.read_bytes(), ledger.read_bytes()) == before
        run(collector_setup + '\nrpm() { [[ "$1" = -qa ]] && return 73; [[ "$1" = -qf ]] && echo libavif.src.rpm; }; ' + action, work, 73)
        assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    seed_locks()
    run(collector_setup + '\nphp_libs() { return 0; }; do_lock', work)
    assert lockfile.read_text() == foreign and ledger.read_text() == ''
    seed_locks()
    run(collector_setup + '\nrpm() { [[ "$1" = -qf ]] && echo libavif.src.rpm; return 0; }; do_lock', work)
    assert lockfile.read_text() == foreign and ledger.read_text() == ''
    seed_locks()
    before = lockfile.read_bytes(), ledger.read_bytes()
    queries = work / 'repoquery-count'
    queries.write_text('0')
    run(collector_setup + f'''
dnf() {{ count=$(cat {shlex.quote(str(queries))}); count=$((count + 1)); echo "$count" > {shlex.quote(str(queries))}; [[ "$count" -gt 1 ]] && return 73; printf 'libavif\\tepel\\nlibavif-devel\\tepel\\n'; }}
do_list
''', work, 73)
    assert (lockfile.read_bytes(), ledger.read_bytes()) == before

    for commit in (1, 2, 3):
        seed_locks()
        strip_comments()
        before = lockfile.read_bytes(), ledger.read_bytes()
        run(collector_setup + f'''
INSTALLED_VERSION=1.1 MOVE_COUNT=0
mv() {{ MOVE_COUNT=$((MOVE_COUNT + 1)); [[ "$MOVE_COUNT" -eq {commit} ]] && return 76; command mv "$@"; }}
write_block libavif libavif-devel
''', work, 76)
        if commit < 3:
            assert lockfile.read_bytes() == before[0]
        if commit == 1:
            assert ledger.read_bytes() == before[1]
        strip_comments()
        live_version = '0.11' if commit < 3 else '1.1'
        result = run(collector_setup + '\nowned_entries', work)
        assert result.stdout == records(live_version)
        run(collector_setup + '\nINSTALLED_VERSION=1.1; write_block libavif libavif-devel', work)
        assert ledger.read_text() == records('1.1')
        strip_comments()
        run(collector_setup + '\ndo_unlock', work)
        assert lockfile.read_text() == foreign
        assert not list(work.glob('*.centminmod-php-libs-owned.??????'))
    seed_locks()
    before = lockfile.read_bytes(), ledger.read_bytes()
    run(collector_setup + '\nawk() { [[ "$1" = *\'foreign[$0]\'* ]] && return 76; command awk "$@"; }; write_block libavif', work, 76)
    assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    print('PASS: exact ownership survives DNF comment rewrite, preserves foreign pins, and recovers all publication faults; failed queries preserve locks')

    # DNF's real EL10 header contains both whitespace and an interpreter flag.
    bindir = work / 'dnf-bin'
    bindir.mkdir()
    interpreter = bindir / 'python-fixture'
    interpreter.write_text('#!/bin/bash\n[[ "$1" = -s && "$2" = -c ]] || exit 75\nprintf "/etc/dnf/plugins,/admin/plugins\\n"\n')
    interpreter.chmod(0o755)
    (bindir / 'dnf').write_text('#! ' + str(interpreter) + ' -s\n')
    (bindir / 'dnf').chmod(0o755)
    result = run(lock_functions + '\nPATH=' + shlex.quote(str(bindir))
                 + ':$PATH; [[ $(command -v dnf) = ' + shlex.quote(str(bindir / 'dnf'))
                 + ' ]] || exit 75; dnf_plugin_paths', work)
    assert result.stdout == '/etc/dnf/plugins,/admin/plugins\n'
    interpreter.write_text('#!/bin/bash\nexit 73\n')
    run(lock_functions + '\nPATH=' + shlex.quote(str(bindir))
        + ':$PATH; dnf_plugin_paths', work, 73)

    # Execute the actual Python configuration/canonical-path gate. The local
    # DNF API fixture reads real private config files through ConfigParser.
    admin_plugins = work / 'admin-plugins'
    admin_plugins.mkdir()
    (work / 'dnf.py').write_text(f'''
import configparser
class Conf:
    pluginconfpath = [{str(admin_plugins)!r}]
    def read(self): pass
class Base:
    def __init__(self): self.conf = Conf()
class Plugin:
    @classmethod
    def read_config(cls, conf):
        parser = configparser.ConfigParser()
        parser.read([path + '/' + cls.name + '.conf' for path in conf.pluginconfpath])
        return parser
''')
    update_marker = work / 'native-dnf-update'
    fake_dnf = bindir / 'dnf'
    fake_dnf.write_text(f'#! {sys.executable} -s\nimport pathlib\npathlib.Path({str(update_marker)!r}).touch()\n')
    fake_dnf.chmod(0o755)
    active_foreign = work / 'active-foreign.list'
    active_foreign.write_text('active-user-pin-0:3-1.*\n')
    active_config = admin_plugins / 'versionlock.conf'
    active_config.write_text('[main]\nlocklist=' + str(active_foreign) + '\n')
    real_paths = function(lock_functions, 'dnf_plugin_paths')
    native_setup = lock_setup + '\nPATH=' + shlex.quote(str(bindir)) + ':$PATH\n' + real_paths
    seed_locks()
    before = lockfile.read_bytes(), ledger.read_bytes(), active_foreign.read_bytes()
    result = run(native_setup + '\ndo_update', work, 1)
    assert 'different versionlock locklist' in result.stderr and not update_marker.exists()
    assert (lockfile.read_bytes(), ledger.read_bytes(), active_foreign.read_bytes()) == before
    active_config.write_text('[main]\nenabled=1\n')
    result = run(native_setup + '\ndo_update', work, 1)
    assert 'no configured versionlock locklist' in result.stderr and not update_marker.exists()
    assert (lockfile.read_bytes(), ledger.read_bytes(), active_foreign.read_bytes()) == before
    # Configured symlink and canonical target identify the same active list.
    active_config.write_text('[main]\nlocklist=' + str(target) + '\n')
    run(native_setup + '\ndo_update', work)
    assert update_marker.exists() and lockfile.is_symlink()
    (work / 'dnf.py').unlink()

    seed_locks()
    negative = '!other-package-0:2-1.*\n'
    lockfile.write_text(lockfile.read_text() + negative)
    result = run(collector_setup + '''
dnf() {
  [[ "$1" = -y && "$2" = --refresh && "$3" = --setopt=skip_if_unavailable=True && "$4" = --disablerepo=mariadb ]] || return 75
  [[ "$5" = --setopt=pluginconfpath=/etc/dnf/plugins,* && "$6" = update ]] || return 75
  overlay=${5##*,}
  [[ $(cat "$overlay/locks.list") = $'user-package-0:9.0-1.*\\nImageMagick-0:7-1.*\\n!other-package-0:2-1.*' ]] || return 75
  [[ $(owned_entries) = $'libavif-0:0.11-1.*\\nlibavif-devel-0:0.11-1.*' ]] || return 75
  [[ $(cat "$overlay/versionlock.conf") = $'[main]\\nlocklist='"$overlay/locks.list" ]] || return 75
  INSTALLED_VERSION=1.1
}
do_update
''', work)
    assert negative in lockfile.read_text() and ledger.read_text() == records('1.1')
    seed_locks()
    forbidden_version = '!libavif-0:1.1-1.*\n'
    lockfile.write_text(lockfile.read_text() + forbidden_version)
    run(collector_setup + '\ndo_lock', work)
    assert forbidden_version in lockfile.read_text() and ledger.read_text() == records('0.11')
    assert records('0.11') in lockfile.read_text()
    seed_locks()
    before = lockfile.read_bytes(), ledger.read_bytes()
    run(collector_setup + '\ndnf_plugin_paths() { return 73; }; do_update', work, 73)
    assert (lockfile.read_bytes(), ledger.read_bytes()) == before

    # A real TERM during the actual update function leaves ownership recoverable.
    seed_locks()
    overlay_setup = f'''
mktemp() {{ if [[ "$1" = -d ]]; then command mktemp -d {shlex.quote(str(work / 'overlay.XXXXXX'))}; else command mktemp "$@"; fi; }}
'''
    run(collector_setup + overlay_setup + '\ndnf() { builtin kill -TERM "$BASHPID"; }; do_update', work, 143)
    assert ledger.read_text() == records('0.11') and records('0.11') in lockfile.read_text()
    assert not list(work.glob('overlay.??????'))
    strip_comments()
    result = run(collector_setup + '\nblock_names; do_update', work)
    assert 'libavif\nlibavif-devel\n' in result.stdout and ledger.read_text() == records('1.1')

    # A subpackage of a locked source rpm (EPEL aom beside libaom) is updated
    # and locked with it, whether it was installed before the update or the
    # update pulled it in; a foreign pin on it stays the owner.
    # TOOLS_BEFORE/TOOLS_AFTER: libavif-tools is installed before/after the
    # update; TOOLS_REPO(_AFTER): the repo it came from (after the update);
    # QA_FAIL_AFTER: rpm -qa fails after the update; RENAMED: the update
    # replaced every package with newavif; NOSRC: a package with no source rpm.
    sibling_setup = collector_setup + '''
TOOLS_AFTER=y TOOLS_REPO=epel
base_repos() { printf '%s\\n' anaconda System @System commandline @commandline baseos; }
rpm() {
  case "$1 $3" in
    -qa*) [[ "$INSTALLED_VERSION" = 1.1 && -n "$QA_FAIL_AFTER" ]] && return 73
      [[ -n "$OTHERFAM" ]] && printf 'webp.src.rpm\\tlibwebp\\n'
      [[ "$INSTALLED_VERSION" = 1.1 && -n "$RENAMED" ]] && { printf 'newavif.src.rpm\\tnewavif\\n'; return 0; }
      printf 'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibavif-devel\\n'
      if [[ "$INSTALLED_VERSION" = 1.1 ]]; then [[ -n "$TOOLS_AFTER" ]]; else [[ -n "$TOOLS_BEFORE" ]]; fi && printf 'libavif.src.rpm\\tlibavif-tools\\n'
      [[ -n "$NOSRC" ]] && printf '(none)\\tlibnosrc\\n(none)\\tgpg-pubkey\\n'
      printf 'other.src.rpm\\tkernel\\n' ;;
    -qf*) echo libavif.src.rpm ;;
    -q*) shift 3; for name in "$@"; do printf '%s-0:%s-1.*\\n' "$name" "$INSTALLED_VERSION"; done ;;
  esac
}
dnf() {
  [[ "$1" = -y ]] && { echo "DNF_ARGS ${*: -3}"; INSTALLED_VERSION=1.1; TOOLS_REPO=${TOOLS_REPO_AFTER:-$TOOLS_REPO}; return ${DNF_STATUS:-0}; }
  shift 6; for name in "$@"; do printf '%s\\t%s\\n' "$name" "$([[ "$name" = libavif-tools ]] && echo "$TOOLS_REPO" || echo epel)"; done
}
'''
    tools = 'libavif-tools-0:1.1-1.*\n'
    for before in ('', 'y'):
        seed_locks()
        result = run(sibling_setup + f'\nTOOLS_BEFORE={before}; do_update', work)
        assert ledger.read_text() == records('1.1') + tools and tools in lockfile.read_text(), before
        assert ('DNF_ARGS libavif libavif-devel libavif-tools' in result.stdout) == bool(before), before
        assert 'dnf update removed' not in result.stderr, before
    # An installed sibling pinned outside the block (user, other menu option
    # or a lost marker) keeps its whole family at the installed versions: dnf
    # cannot update aom while libaom of the same source rpm stays pinned. The
    # warning names the exact entries to delete; other families still update.
    for pin in ('libavif-tools-0:0.5-1.*\n', '\n# Added lock on Fri Nov 20 01:02:03 2026\nlibavif-tools-0:0.11-1.*\n'):
        seed_locks()
        lockfile.write_text(lockfile.read_text() + pin)
        result = run(sibling_setup + '\nTOOLS_BEFORE=y; do_update', work)
        entry = pin.strip().splitlines()[-1]
        assert 'DNF_ARGS' not in result.stdout and ledger.read_text() == records('0.11'), pin
        assert lockfile.read_text().count('libavif-tools') == 1 and records('0.11') in lockfile.read_text(), pin
        assert 'menu 5 cannot update libavif libavif-devel:' in result.stderr, result.stderr
        assert f"dnf versionlock delete '{entry}'\n" in result.stderr, result.stderr
    seed_locks()
    run(sibling_setup + '\nOTHERFAM=y; write_block libavif libavif-devel libwebp', work)
    lockfile.write_text(lockfile.read_text() + 'libavif-tools-0:0.5-1.*\n')
    result = run(sibling_setup + '\nOTHERFAM=y TOOLS_BEFORE=y; do_update', work)
    assert re.search(r'^DNF_ARGS \S+ update libwebp$', result.stdout, re.M), result.stdout
    assert 'menu 5 cannot update libavif libavif-devel:' in result.stderr and 'libwebp' not in result.stderr
    # A foreign pin on the named package itself blocks it the same way.
    seed_locks()
    lockfile.write_text(lockfile.read_text() + 'libavif-0:0.5-1.*\n')
    result = run(sibling_setup + '\nTOOLS_BEFORE=y; do_update', work)
    assert 'DNF_ARGS' not in result.stdout and "delete 'libavif-0:0.5-1.*'\n" in result.stderr
    assert ledger.read_text() == records('0.11') + 'libavif-tools-0:0.11-1.*\n'
    # Exclusions and pins on siblings that are not installed block nothing.
    for pin, before in (('!libavif-tools-0:1.1-1.*\n', 'y'), ('libavif-tools-0:0.5-1.*\n', '')):
        seed_locks()
        lockfile.write_text(lockfile.read_text() + pin)
        result = run(sibling_setup + f'\nTOOLS_BEFORE={before}; do_update', work)
        assert 'cannot update' not in result.stderr and 'DNF_ARGS' in result.stdout, pin
        assert lockfile.read_text().count(pin) == 1, pin
    # A failed family query stops before dnf runs and changes nothing.
    seed_locks()
    lockfile.write_text(lockfile.read_text() + 'libavif-tools-0:0.5-1.*\n')
    before = lockfile.read_bytes(), ledger.read_bytes()
    result = run(sibling_setup + '\nforeign_family_locks() { return 73; }; TOOLS_BEFORE=y; do_update', work, 73)
    assert 'DNF_ARGS' not in result.stdout and (lockfile.read_bytes(), ledger.read_bytes()) == before
    # A sibling from a base repo or a local rpm file stays unlocked and out of
    # the update, as in do_lock; a local rpm the update replaced from epel is
    # locked.
    for repo in ('baseos', '@commandline', 'commandline'):
        seed_locks()
        result = run(sibling_setup + f'\nTOOLS_BEFORE=y TOOLS_REPO={repo}; do_update', work)
        assert ledger.read_text() == records('1.1') and 'libavif-tools' not in lockfile.read_text(), repo
        assert 'DNF_ARGS update libavif libavif-devel' in result.stdout, repo
    seed_locks()
    result = run(sibling_setup + '\nTOOLS_BEFORE=y TOOLS_REPO=@commandline TOOLS_REPO_AFTER=epel; do_update', work)
    assert 'DNF_ARGS update libavif libavif-devel' in result.stdout
    assert ledger.read_text() == records('1.1') + tools and tools in lockfile.read_text()
    # A sibling the update removed, or a locked package removed earlier, drops
    # out of the block instead of failing the relock.
    seed_locks()
    result = run(sibling_setup + '\nTOOLS_BEFORE=y TOOLS_AFTER=; do_update', work)
    assert ledger.read_text() == records('1.1') and 'libavif-tools' not in lockfile.read_text()
    assert 'dnf update removed libavif-tools' in result.stderr
    # An update that replaced every saved package fails closed: locks kept.
    seed_locks()
    for dnf_status, expected in ((0, 1), (42, 42)):
        seed_locks()
        result = run(sibling_setup + f'\nRENAMED=y DNF_STATUS={dnf_status}; do_update', work, expected)
        assert 'no locked PHP library package is installed' in result.stderr and 'rerun centmin.sh menu 5' in result.stderr
        assert ledger.read_text() == records('0.11') and records('0.11') in lockfile.read_text()
    # One family replaced while another survives: the survivors stay locked and
    # the dropped family is reported; the post-build lock covers replacements.
    seed_locks()
    webp = lambda version: f'libwebp-0:{version}-1.*\n'
    run(sibling_setup + '\nOTHERFAM=y; write_block libavif libavif-devel libwebp', work)
    result = run(sibling_setup + '\nOTHERFAM=y RENAMED=y; do_update', work)
    assert 'dnf update removed libavif libavif-devel' in result.stderr
    assert ledger.read_text() == webp('1.1') and 'libavif' not in lockfile.read_text()
    # A failed sibling query before the update stops before dnf runs.
    seed_locks()
    before = lockfile.read_bytes(), ledger.read_bytes()
    result = run(sibling_setup + '\nrpm() { [[ "$1" = -qa ]] && return 73; return 0; }; do_update', work, 73)
    assert 'DNF_ARGS' not in result.stdout and (lockfile.read_bytes(), ledger.read_bytes()) == before
    seed_locks()
    lockfile.write_text(lockfile.read_text().replace('libavif-0:0.11-1.*\n', 'libavif-0:0.11-1.*\nlibgone-0:1-1.*\n'))
    ledger.write_text(ledger.read_text() + 'libgone-0:1-1.*\n')
    result = run(sibling_setup + '\ndo_update', work)
    assert 'DNF_ARGS libavif libavif-devel libavif-tools' not in result.stdout and 'libgone' not in result.stdout
    assert ledger.read_text() == records('1.1') + tools and 'libgone' not in lockfile.read_text()
    # Nothing installed: no bare dnf update (it would update the whole system).
    seed_locks()
    result = run(sibling_setup + '\nrpm() { [[ "$1" = -qa ]] && echo; return 0; }; do_update', work)
    assert 'DNF_ARGS' not in result.stdout and ledger.read_text() == records('0.11')
    # Packages without a source rpm, e.g. gpg-pubkey, are never siblings.
    seed_locks()
    run(sibling_setup + '\nNOSRC=y; write_block libavif libavif-devel libnosrc; do_update', work)
    assert 'libnosrc-0:1.1-1.*\n' in ledger.read_text() and 'gpg-pubkey' not in lockfile.read_text()
    # A failed sibling query after the update warns how to finish the job and
    # relocks the saved names; a sibling it pulled in waits for that lock.
    seed_locks()
    result = run(sibling_setup + '\nQA_FAIL_AFTER=y; do_update', work)
    assert 'could not check for new sibling packages' in result.stderr and 'run: bash ' in result.stderr
    assert ledger.read_text() == records('1.1') and 'libavif-tools' not in lockfile.read_text()
    print('PASS: update locks new and existing sibling subpackages; foreign pins, base-repo and source-less packages and removed packages handled')

    # Use the host's native flock syscall on the actual inherited fd9; this
    # remains a real kernel/process concurrency check on macOS and Linux.
    mutex = work / 'helper-mutex'
    flock_setup = f'''
LOCK_MUTEX={shlex.quote(str(mutex))}
flock() {{ {shlex.quote(sys.executable)} -c 'import fcntl, sys; fcntl.flock(int(sys.argv[1]), fcntl.LOCK_EX)' "${{@: -1}}"; }}
'''
    ready, release, waiting, done = (work / name for name in ('update-ready', 'update-release', 'unlock-waiting', 'unlock-done'))
    isolated_env = {key: os.environ[key] for key in ('PATH', 'TMPDIR') if key in os.environ}
    isolated_env['LC_ALL'] = 'C'

    def wait_for(path, process):
        deadline = time.monotonic() + 5
        while not path.exists() and time.monotonic() < deadline:
            assert process.poll() is None, process.communicate()
            time.sleep(0.02)
        assert path.exists(), path

    seed_locks()
    first = subprocess.Popen(['bash', '-c', collector_setup + flock_setup + overlay_setup + f'''
dnf() {{ touch {shlex.quote(str(ready))}; while [[ ! -f {shlex.quote(str(release))} ]]; do sleep 0.02; done; INSTALLED_VERSION=1.1; }}
mutate do_update
'''], cwd=work, env=isolated_env, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    second = None
    try:
        wait_for(ready, first)
        second = subprocess.Popen(['bash', '-c', collector_setup + flock_setup + f'''
flock() {{ touch {shlex.quote(str(waiting))}; {shlex.quote(sys.executable)} -c 'import fcntl, sys; fcntl.flock(int(sys.argv[1]), fcntl.LOCK_EX)' "${{@: -1}}"; }}
mutate do_unlock && touch {shlex.quote(str(done))}
'''], cwd=work, env=isolated_env, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        wait_for(waiting, second)
        time.sleep(0.1)
        assert second.poll() is None and not done.exists()
        assert ledger.read_text() == records('0.11') and records('0.11') in lockfile.read_text()
        release.touch()
        output = first.communicate(timeout=5)
        assert first.returncode == 0, output
        output = second.communicate(timeout=5)
        assert second.returncode == 0 and done.exists(), output
        assert lockfile.read_text() == foreign and ledger.read_text() == ''
    finally:
        release.touch()
        for process in (first, second):
            if process is not None and process.poll() is None:
                process.terminate()
                process.communicate(timeout=5)
    assert not list(work.glob('overlay.??????'))
    seed_locks()
    before = lockfile.read_bytes(), ledger.read_bytes()
    run(collector_setup + flock_setup + '\nflock() { return 73; }; mutate do_unlock', work, 73)
    assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    print('PASS: per-invocation DNF overlay retains foreign pins/exclusions; real TERM recovery and kernel-serialized concurrent mutations')

    # Discovery failures pass through actual php_targets/php_libs rather than
    # their collector mocks, using only owned executable fixture paths.
    phpconfig = work / 'php-config'
    phpconfig.write_text('#!/bin/bash\nexit 73\n')
    phpconfig.chmod(0o755)
    phpbin = work / 'php-fixture'
    phpbin.touch()
    phpbin.chmod(0o755)
    discovery_setup = lock_setup.replace('/usr/local/bin/php-config', str(phpconfig)) + function(lock_functions, 'php_libs') + f'''
PHP_BINARIES={shlex.quote(str(phpbin))}
ensure_plugin() {{ return 0; }}
'''
    for action in ('do_check', 'do_lock', 'do_list'):
        seed_locks()
        before = lockfile.read_bytes(), ledger.read_bytes()
        run(discovery_setup + '\n' + action, work, 73)
        assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    phpconfig.write_text('#!/bin/bash\nprintf "' + str(work / 'absent-extensions') + '\\n"\n')
    for action in ('do_check', 'do_lock', 'do_list'):
        seed_locks()
        before = lockfile.read_bytes(), ledger.read_bytes()
        run(discovery_setup + '\nldd() { return 73; }; ' + action, work, 73)
        assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    phpconfig.unlink()
    run(discovery_setup + '\nphp_targets', work, 127)
    run(discovery_setup + '\nPHP_BINARIES=""; php_targets', work)
    for mock in (
            'sort() { return 73; }',
            'sed() { return 73; }',
            'base_repos() { return 73; }',
            'awk() { [[ "$*" = *\'foreign[$0] = 1; next} !($0 in foreign)\'* ]] && return 73; command awk "$@"; }',
            'rpm() { return 73; }'):
        seed_locks()
        before = lockfile.read_bytes(), ledger.read_bytes()
        run(collector_setup + '\n' + mock + '; do_lock', work, 73)
        assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    run(lock_setup + '\nrpm() { echo "file $4 is not owned by any package"; return 1; }; rpm_file_record "%{SOURCERPM}" /custom/lib.so', work)
    run(lock_setup + '\nrpm() { return 1; }; rpm_file_record "%{SOURCERPM}" /custom/lib.so', work, 1)
    release_file = work / 'redhat-release'
    repodir = work / 'repos'
    repodir.mkdir()
    (repodir / 'vendor.repo').write_text('[baseos]\n')
    base_setup = function(lock_functions, 'base_repos').replace('/etc/redhat-release', str(release_file)).replace('/etc/yum.repos.d', str(repodir))
    run(lock_setup + '\n' + base_setup + '\nrpm() { return 73; }; base_repos', work, 73)
    result = run(lock_setup + '\n' + base_setup + '\nrpm() { echo AlmaLinux; }; base_repos', work)
    assert 'baseos\n' in result.stdout
    assert 'anaconda\n' in result.stdout and 'AppStream\n' in result.stdout and 'BaseOS\n' in result.stdout
    run(lock_setup + '\n' + base_setup + '\nrpm() { echo AlmaLinux; }; awk() { return 73; }; base_repos', work, 73)
    # AlmaLinux extras ships epel-release with the OS vendor (AlmaLinux) until
    # EPEL's own build replaces it; its repos are never base. Other vendor
    # repo files and unowned repo files are classified as before.
    (repodir / 'epel.repo').write_text('[epel]\n[epel-testing]\n')
    (repodir / 'epel-next.repo').write_text('[epel-next]\n')
    (repodir / 'local.repo').write_text('[localrepo]\n')
    owners = '''rpm() {
  case "$4" in
    */redhat-release) echo AlmaLinux ;;
    */epel.repo) printf 'epel-release\\tAlmaLinux' ;;
    */epel-next.repo) printf 'epel-next-release\\tAlmaLinux' ;;
    */local.repo) echo "file $4 is not owned by any package"; return 1 ;;
    *) printf 'almalinux-repos\\tAlmaLinux' ;;
  esac
}'''
    result = run(lock_setup + '\n' + base_setup + '\n' + owners + '; base_repos', work)
    assert 'baseos\n' in result.stdout and not re.search(r'^(epel|epel-testing|epel-next|localrepo)$', result.stdout, re.M), result.stdout
    for name in ('epel.repo', 'epel-next.repo', 'local.repo'):
        (repodir / name).unlink()
    seed_locks()
    run(collector_setup + '''
rpm() { [[ "$1" = -qf ]] && { echo "file $4 is not owned by any package"; return 1; }; return 0; }
do_lock
''', work)
    assert lockfile.read_text() == foreign and ledger.read_text() == ''

    seed_locks()
    status_setup = collector_setup + '''
dnf() { [[ " $* " = *' --disablerepo=mariadb '* ]] || return 75; [[ "$2" = check-update ]] && { echo 'libavif.x86_64 1.1-1 epel'; return 100; }; echo 'libavif.so.16()(64bit)'; }
rpm() { [[ "$2" = --provides ]] && { echo 'libavif.so.15()(64bit)'; return 0; }; echo 0.11-1; }
'''
    for mock in (
            'block_names() { return 73; }',
            'dnf() { return 73; }',
            "dnf() { [[ \"$2\" = check-update ]] && { echo 'libavif.x86_64 1.1-1 epel'; return 100; }; return 73; }",
            'rpm() { return 73; }',
            "rpm() { [[ \"$2\" = --provides ]] && { echo 'libavif.so.15()(64bit)'; return 0; }; return 73; }",
            'sonames() { return 73; }',
            'comm() { return 73; }'):
        before = lockfile.read_bytes(), ledger.read_bytes()
        result = run(status_setup + '\n' + mock + '; do_status', work, 73)
        assert 'SONAME CHANGE' not in result.stdout and 'no PHP library locks' not in result.stdout
        assert (lockfile.read_bytes(), ledger.read_bytes()) == before
    status_hint = 'run centmin.sh menu option 5 to update held packages'
    result = run(status_setup + '\ndo_status', work)
    assert 'SONAME CHANGE removes: libavif.so.15' in result.stdout and 'cannot update' not in result.stdout
    assert status_hint in result.stdout
    # no held update: no menu 5 hint
    result = run(status_setup + '\ndnf() { return 0; }; do_status', work)
    assert '2 locked packages' in result.stdout and status_hint not in result.stdout, result.stdout
    # status names the foreign sibling pin that keeps menu 5 from updating,
    # and gives no menu 5 hint when every held package is in such a family.
    lockfile.write_text(lockfile.read_text() + '\n# Added lock on Fri Nov 20 01:02:03 2026\nlibavif-tools-0:0.11-1.*\n')
    result = run(status_setup + "\nrpm() { [[ \"$1\" = -qa ]] && { printf 'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibavif-devel\\nlibavif.src.rpm\\tlibavif-tools\\n'; return 0; }; "
                 "[[ \"$2\" = --provides ]] && { echo 'libavif.so.15()(64bit)'; return 0; }; echo 0.11-1; }; do_status", work)
    assert "menu 5 cannot update libavif libavif-devel: packages built from the same source rpm have version locks menu 5 does not own:\n  libavif-tools-0:0.11-1.*\n" in result.stdout, result.stdout
    assert "dnf versionlock delete 'libavif-tools-0:0.11-1.*'\n" in result.stdout and 'held: libavif' in result.stdout
    assert status_hint not in result.stdout, result.stdout
    full_lock_script = (REPO / 'tools/php-libs-versionlock.sh').read_text()
    dispatch = full_lock_script[full_lock_script.index('if [[ "$1" != \'check\''):]
    run(lock_setup + '\nrpm() { return 73; }; set -- lock\n' + dispatch, work, 73)
    run(lock_setup + '\nrpm() { echo unknown; }; set -- lock\n' + dispatch, work, 1)
    result = run(lock_setup + '\nrpm() { echo 7; }; set -- lock\n' + dispatch, work)
    assert 'EL7 repos are frozen' in result.stdout
    print('PASS: actual discovery/filter/status failures preserve locks; genuine unowned libraries and empty queries remain valid')

    # Cloud and DVD images: anaconda records install media AppStream packages
    # as from_repo AppStream, not the configured appstream repo id. PHP links
    # libselinux (anaconda); python3-libselinux (AppStream) is its sibling and
    # an OS vendor package, so it is never locked, and locks older versions
    # of this script made are removed by lock and update. PYREPO: the repo
    # python3-libselinux came from.
    vendor_setup = collector_setup + '\n' + base_setup + '\n' + function(lock_functions, 'base_origin') + '''
php_libs() { printf '%s\\n' /test/libavif.so /test/libselinux.so; }
PYREPO=AppStream
rpm() {
  case "$1" in
    -qf) case "$4" in
           /test/libavif.so) echo libavif.src.rpm ;;
           /test/libselinux.so) echo libselinux.src.rpm ;;
           *) echo AlmaLinux ;;
         esac ;;
    -qa) printf 'libavif.src.rpm\\tlibavif\\nlibavif.src.rpm\\tlibavif-devel\\nlibselinux.src.rpm\\tlibselinux\\nlibselinux.src.rpm\\tpython3-libselinux\\n' ;;
    -q) shift 3; for name in "$@"; do printf '%s-0:%s-1.*\\n' "$name" "$INSTALLED_VERSION"; done ;;
  esac
}
dnf() {
  local args=" $* "
  [[ "$1" = -y ]] && { echo "DNF_UPDATE${args##* update}"; INSTALLED_VERSION=1.1; return 0; }
  if [[ "$2" = check-update ]]; then
    [[ -n "$HELD" ]] || return 0
    for name in "$@"; do
      case "$name" in
        libavif|python3-libselinux) echo "$name.x86_64 1.1-1 repo" ;;
      esac
    done
    return 100
  fi
  [[ -n "$REPOQUERY_FAIL" ]] && return 73
  [[ "$3" = repoquery ]] || return 0
  shift 6
  for name in "$@"; do
    case "$name" in
      libselinux) printf '%s\\tanaconda\\n' "$name" ;;
      python3-libselinux) printf '%s\\t%s\\n' "$name" "$PYREPO"; if [[ -n "${PYEXTRA+x}" ]]; then printf '%s\\t%s\\n' "$name" "$PYEXTRA"; fi ;;
      libavif) printf '%s\\tepel\\n' "$name"; if [[ -n "$MIXED" ]]; then printf '%s\\tAppStream\\n' "$name"; fi ;;
      *) printf '%s\\tepel\\n' "$name" ;;
    esac
  done
}
'''
    pyselinux = lambda version: f'python3-libselinux-0:{version}-1.*\n'
    for repo in ('AppStream', 'BaseOS', 'anaconda', 'baseos'):
        ledger.unlink(missing_ok=True)
        lockfile.write_text(foreign)
        run(vendor_setup + f'\nPYREPO={repo}; do_lock', work)
        assert ledger.read_text() == records('0.11') and 'python3-libselinux' not in lockfile.read_text(), repo
    # Non-base origin control: the same sibling from a third-party repo is locked.
    ledger.unlink()
    lockfile.write_text(foreign)
    run(vendor_setup + '\nPYREPO=epel; do_lock', work)
    assert pyselinux('0.11') in ledger.read_text() and pyselinux('0.11') in lockfile.read_text()
    # An owned lock on it is removed by update, which does not update it.
    seed_locks()
    run(vendor_setup + '\nwrite_block libavif libavif-devel python3-libselinux', work)
    assert pyselinux('0.11') in ledger.read_text()
    result = run(vendor_setup + '\ndo_update', work)
    assert 'unlocking OS vendor or local rpm packages: python3-libselinux' in result.stdout
    assert 'DNF_UPDATE libavif libavif-devel \n' in result.stdout
    assert ledger.read_text() == records('1.1') and 'python3-libselinux' not in lockfile.read_text()
    # Only vendor packages owned: update unlocks them and runs no dnf update.
    seed_locks()
    run(vendor_setup + '\nwrite_block python3-libselinux', work)
    result = run(vendor_setup + '\ndo_update', work)
    assert 'DNF_UPDATE' not in result.stdout and ledger.read_text() == ''
    assert lockfile.read_text() == foreign
    # A failed origin query stops update before dnf runs.
    seed_locks()
    run(vendor_setup + '\nwrite_block libavif libavif-devel python3-libselinux', work)
    before = lockfile.read_bytes(), ledger.read_bytes()
    result = run(vendor_setup + '\nREPOQUERY_FAIL=y; do_update', work, 73)
    assert 'DNF_UPDATE' not in result.stdout and (lockfile.read_bytes(), ledger.read_bytes()) == before
    result = run(vendor_setup + '\nbase_origin() { return 73; }; do_update', work, 73)
    assert 'DNF_UPDATE' not in result.stdout and (lockfile.read_bytes(), ledger.read_bytes()) == before
    # The forum report: unmarked locks (no ledger) include python3-libselinux.
    # status names it for removal, not as held; lock adopts and removes it
    # without a rebuild. A bare pin on libselinux (anaconda, never locked by
    # this script) is not adopted, even with its comment stripped.
    selinux_pin = 'libselinux-0:0.11-1.*\n'
    ledger.unlink()
    lockfile.write_text(foreign + records('0.11') + pyselinux('0.11') + selinux_pin)
    result = run(vendor_setup + '\ndo_status', work)
    assert 'next menu 5 run adopts: libavif libavif-devel python3-libselinux\n' in result.stdout
    assert 'run removes: python3-libselinux\n  to remove them now without rebuilding PHP, run: bash ' in result.stdout
    assert re.search(r'without rebuilding PHP, run: bash \S+ lock\n', result.stdout)
    assert '2 locked packages: libavif libavif-devel' in result.stdout and not ledger.exists()
    result = run(vendor_setup + '\ndo_lock', work)
    assert 'adopted unmarked locks: libavif libavif-devel python3-libselinux\n' in result.stdout
    assert ledger.read_text() == records('0.11') and pyselinux('0.11') not in lockfile.read_text()
    assert selinux_pin in lockfile.read_text()
    result = run(vendor_setup + '\ndo_status', work)
    assert 'python3-libselinux' not in result.stdout
    # update adopts and unlocks in the same run, and updates only the rest.
    for repo in ('AppStream', 'BaseOS'):
        ledger.unlink()
        lockfile.write_text(foreign + records('0.11') + pyselinux('0.11'))
        result = run(vendor_setup + f'\nPYREPO={repo}; do_update', work)
        assert 'adopted unmarked locks: libavif libavif-devel python3-libselinux\n' in result.stdout, repo
        assert 'unlocking OS vendor or local rpm packages: python3-libselinux' in result.stdout, repo
        assert 'DNF_UPDATE libavif libavif-devel \n' in result.stdout, repo
        assert ledger.read_text() == records('1.1') and 'python3-libselinux' not in lockfile.read_text(), repo
    # A second record of unknown origin (rpm -i) keeps an AppStream name locked.
    seed_locks()
    run(vendor_setup + '\nwrite_block python3-libselinux', work)
    result = run(vendor_setup + "\nPYEXTRA=''; do_update", work)
    assert 'unlocking' not in result.stdout and 'DNF_UPDATE python3-libselinux \n' in result.stdout
    assert ledger.read_text() == pyselinux('1.1')
    # A dnf-added pin on the installed version stays foreign; so does a bare
    # pin on a package with no recorded origin (rpm -i).
    for pin, repo in (('# Added lock on Wed Oct 21 16:37:14 2026\n' + pyselinux('0.11'), 'AppStream'), (pyselinux('0.11'), '')):
        ledger.unlink()
        lockfile.write_text(foreign + records('0.11') + '\n' + pin)
        result = run(vendor_setup + f'\nPYREPO={repo}; do_lock', work)
        assert 'adopted unmarked locks: libavif libavif-devel\n' in result.stdout, repr(repo)
        assert pin in lockfile.read_text() and 'python3-libselinux' not in ledger.read_text(), repr(repo)
    # A name installed with mixed origins stays locked and is updated.
    seed_locks()
    result = run(vendor_setup + '\nMIXED=y; do_update', work)
    assert 'unlocking' not in result.stdout and 'DNF_UPDATE libavif libavif-devel \n' in result.stdout
    assert ledger.read_text() == records('1.1')
    # status: vendor-only locks report removal, not "no locks"; vendor names
    # never reach the held-update query; an origin query failure stops it.
    seed_locks()
    run(vendor_setup + '\nwrite_block python3-libselinux', work)
    result = run(vendor_setup + '\nHELD=y; do_status', work)
    assert 'run removes: python3-libselinux\n' in result.stdout and 'no PHP library locks' not in result.stdout
    assert 'held:' not in result.stdout and 'locked packages' not in result.stdout
    run(vendor_setup + '\nwrite_block libavif libavif-devel python3-libselinux', work)
    result = run(vendor_setup + '\nHELD=y; do_status', work)
    assert '  held: libavif ' in result.stdout and 'held: python3-libselinux' not in result.stdout
    before = lockfile.read_bytes(), ledger.read_bytes()
    result = run(vendor_setup + '\nREPOQUERY_FAIL=y; do_status', work, 73)
    assert 'run removes' not in result.stdout and (lockfile.read_bytes(), ledger.read_bytes()) == before
    # A failed rewrite when only vendor locks are left keeps them and fails.
    seed_locks()
    run(vendor_setup + '\nwrite_block python3-libselinux', work)
    before = lockfile.read_bytes(), ledger.read_bytes()
    result = run(vendor_setup + '\nmv() { return 76; }; do_update', work, 76)
    assert 'DNF_UPDATE' not in result.stdout and (lockfile.read_bytes(), ledger.read_bytes()) == before
    print('PASS: install media AppStream/BaseOS packages are base; older vendor locks are adopted and removed by lock/update; user and origin-less pins stay; mixed origins stay locked')

    # These are actual source fragments, with earlier installer setup omitted.
    install = (REPO / 'inc/nginx_install.inc').read_text()
    call = re.search(r'^\s+patchnginx[^\n]*$', install, re.M).group()
    run('patchnginx() { return 72; };\n' + call + '\nexit 99', work, 72)
    for script in ('centmin.sh', 'centmin-cli.sh'):
        code = (REPO / script).read_text()
        fragment = re.search(r'\{\s*\nngxinstallmain\n\} 2>&1 \| tee[^\n]*\n[^\n]*PIPESTATUS[^\n]*', code).group()
        run(f'CENTMINLOGDIR={shlex.quote(str(work))}; DT=test; ngxinstallmain() {{ return 37; }};\n'
            + fragment + '\nexit 99', work, 1)
        outer_installs = re.findall(r'\} 2>&1 \| tee[^\n]*_install\.log"\nif \[\[.*?\nfi', code, re.S)
        assert len(outer_installs) == 2, (script, len(outer_installs))
        for outer in outer_installs:
            for producer, logging in ((0, 0), (37, 0), (0, 74), (37, 74)):
                run(f'''
CENTMINLOGDIR={shlex.quote(str(work))} SCRIPT_VERSION=test DT=test
funct_centmininstall() {{ return {producer}; }}
tee() {{ cat >/dev/null; return {logging}; }}
{{ funct_centmininstall || exit $?
''' + outer, work, 0 if producer == logging == 0 else 1)
        finish_call = re.search(r'^centminfinish[^\n]*$', code, re.M).group()
        run('centminfinish() { return 77; };\n' + finish_call + '\nexit 99', work, 77)
        wrappers = re.findall(r'^[ \t]*\{\s*\n(?:(?!^[ \t]*\{\s*$).)*?funct_(?:nginx|php)upgrade(?:(?!^[ \t]*\{\s*$).)*?\n\s*\} 2>&1 \| tee[^\n]*\n\s*(?:NGINX|PHP)_UPGRADE_STATUS[^\n]*\n(?:\s*if cmm_php_fatal_pending; then\n.*?\n\s*fi\n)?\s*if \[\[.*?\n\s*fi', code, re.S | re.M)
        assert len(wrappers) == (2 if script == 'centmin.sh' else 5), (script, len(wrappers))
        for wrapper in wrappers:
            for producer, logging, expected in ((0, 0, 0), (37, 0, 37), (0, 74, 74), (37, 74, 37)):
                run(f'''
CENTMINLOGDIR={shlex.quote(str(work))} SCRIPT_VERSION=test DT=test
funct_nginxupgrade() {{ return {producer}; }}; funct_phpupgrade() {{ return {producer}; }}
cmm_php_fatal_pending() {{ return 1; }}; cmm_php_fatal_clear() {{ :; }}
tee() {{ cat >/dev/null; return {logging}; }}
''' + wrapper, work, expected)
            if 'PHP_UPGRADE_STATUS' in wrapper:
                # a failed PHP source download shows the abort message before the exit
                result = run(f'''
CENTMINLOGDIR={shlex.quote(str(work))} SCRIPT_VERSION=test DT=test
funct_phpupgrade() {{ return 37; }}; cecho() {{ echo "$1"; }}
cmm_php_fatal_pending() {{ return 0; }}; cmm_php_fatal_clear() {{ :; }}
''' + wrapper, work, 1)
                assert 'PHP upgrade aborted' in result.stdout and 'php_upgrade' in result.stdout, result.stdout
    finish = function((REPO / 'inc/centminfinish.inc').read_text(), 'centminfinish')
    finish += '\n' + function((REPO / 'inc/php_upgrade.inc').read_text(), 'php_libs_lock_warn')
    result = run(finish + f'''
SCRIPT_DIR={shlex.quote(str(REPO))} CENTMINLOGDIR={shlex.quote(str(work))} DT=test
PHP_LIBS_VERSIONLOCK=y YUMLOG_FILE=/dev/null
ps() {{ :; }}; cmservice() {{ :; }}; cmchkconfig() {{ :; }}; installchecks() {{ :; }}; nvcheck() {{ :; }}
cecho() {{ echo "$1"; }}
bash() {{ return 77; }}
centminfinish
''', work, 0)
    # The install is complete; a failed library lock is reported, not fatal.
    assert 'install completed' in result.stdout and 'version locks were not updated' in result.stdout
    print('PASS: initial nginx install and both entry pipelines stop on failure')

    downloads = (REPO / 'inc/downloads.inc').read_text()
    zlib = function(downloads, 'nginxzlibtarball')
    all_downloads = function(downloads, 'alldownloads')
    other_downloaders = ['phpsrc_preflight', 'yuminstall', 'questions', 'ccachetarball',
                         'ccacheinstall', 'axelsetup', 'nginxtarball', 'freenginxtarball',
                         'csftarball', 'pythontarball', 'mailparsephpexttarball', 'phptarball',
                         'xcachetarball', 'apctarball', 'zopcachetarball', 'memcachetarball',
                         'imagickphpexttarball', 'redisphptarball', 'mongodbphptarball',
                         'swoolephptarball', 'gperftools', 'openssldownload', 'libressldownload',
                         'pcretarball', 'siegetarball', 'mysqltools', 'nsdtarball', 'mariadbrpms']
    download_setup = zlib + '\n' + all_downloads + '\n' + '\n'.join(
        name + '() { :; }' for name in other_downloaders) + f'''
DIR_TMP={shlex.quote(str(src))}
CM_INSTALLDIR={shlex.quote(str(work / 'missing-install-dir'))}
NGX_ZLIBLINKFILE=zlib.tar.gz NGX_ZLIBLINK=https://primary.invalid/zlib NGX_ZLIBLINKLOCAL=https://mirror.invalid/zlib
INITIALINSTALL=y PHP_VERSION=8.3.0 UNATTENDED=y
cecho() {{ :; }}; checklogdetails() {{ :; }}; cmm_php_fatal_pending() {{ return 1; }}
grep() {{ if [[ "$*" = '-c processor /proc/cpuinfo' ]]; then echo 2; else command grep "$@"; fi; }}
phptarball() {{ echo UNEXPECTED_CONTINUATION; }}
'''
    scenarios = [
        'wget() { echo DOWNLOAD; printf invalid > "$NGX_ZLIBLINKFILE"; }; tar() { echo UNEXPECTED_EXTRACTION; return 2; }',
        'wget() { echo UNEXPECTED_DOWNLOAD; return 99; }; tar() { [[ "$1" = -tzf ]] && return 0; return 84; }',
    ]
    for scenario in scenarios:
        for mode in ('n', 'y'):
            (src / 'zlib.tar.gz').write_text('cached archive')
            result = run(download_setup + '\nPARALLEL_MODE=' + mode + '\n' + scenario + '\nalldownloads', work, 1)
            assert 'UNEXPECTED_CONTINUATION' not in result.stdout and 'UNEXPECTED_DOWNLOAD' not in result.stdout
    (src / 'zlib.tar.gz').write_text('cached archive')
    run(download_setup + '\ntar() { return 0; }; wget() { return 99; }; nginxzlibtarball', work)
    run(download_setup + '\nDIR_TMP=/missing-centmin-test-directory; nginxzlibtarball', work, 1)
    print('PASS: zlib invalid mirrors and cached extraction failures cross serial/background dispatch; cache success and cd guard')

    fatal_helpers = ['ngxmoduletarball', 'openssldownload', 'libressldownload',
                     'openrestytarball', 'nginxpcretarball', 'nginxpcretwotarball',
                     'nginxwebdavtarball', 'nginxpgspeedtarball']
    fatal_functions = '\n'.join([function(downloads, name) for name in ['checklogdetails'] + fatal_helpers]
                                + [function((REPO / 'inc/pcre.inc').read_text(), 'pcre_two_needed')])
    check_modules = function((REPO / 'inc/nginx_upgrade.inc').read_text(), 'checknginxmodules')
    fatal_setup = fatal_functions + '\n' + check_modules + f'''
DIR_TMP={shlex.quote(str(src))}
CM_INSTALLDIR={shlex.quote(str(work / 'missing-install-dir'))}
CONFIGSCANBASE={shlex.quote(str(work / 'missing-config-dir'))}
NGX_FANCYINDEXLINKFILE=failure.tar.gz NGX_MEMCLINKFILE=failure.tar.gz
NGX_WEBDAVLINKFILE=failure.tar.gz NGX_PAGESPEEDGITLINKFILE=failure.tar.gz
NGINX_PAGESPEEDGITMASTER=y
OPENSSL_LINKFILE=failure.tar.gz LIBRESSL_LINKFILE=failure.tar.gz PCRELINKFILE=failure.tar.gz PCRETWOLINKFILE=failure.tar.gz
MASTER_OPENSSL_LINKFILE={shlex.quote(str(work / 'missing-master' / 'openssl.tar.gz'))}
MASTER_PCRETWOLINKFILE={shlex.quote(str(work / 'missing-master' / 'pcre2.tar.gz'))}
MASTER_PCRELINKFILE={shlex.quote(str(work / 'missing-master' / 'pcre.tar.gz'))}
NGX_LUANGINXLINKFILE=unused-lua.tar.gz
NGINX_OPENRESTY=y ORESTY_LUANGINX=n NGINX_PAGESPEED=n
CENTOSVER=7 CENTOS_SIX=6 OPENSSL_VERSION=3.5.0 NGINX_VERSION=1.31.6 LIBRESSL_SWITCH=y
cecho() {{ echo "$1"; }}; libresslgeolocation() {{ :; }}; axelsetup() {{ :; }}
curl() {{ echo 'HTTP/1.1 200'; }}; ping() {{ :; }}; dig() {{ :; }}
download_cmd() {{ wget "$@"; }}
grep() {{ if [[ "$*" = '-c processor /proc/cpuinfo' ]]; then echo 2; else command grep "$@"; fi; }}
'''
    for helper in fatal_helpers:
        for failure in ('download', 'extract'):
            for parallel in (False, True):
                archive = src / 'failure.tar.gz'
                archive.unlink(missing_ok=True)
                if failure == 'extract':
                    archive.write_text('cached archive')
                mocks = ('wget() { echo DOWNLOAD_FAILURE; return 73; }; '
                         'tar() { [[ "$1" = -tzf ]] && return 0; echo TAR_FAILURE; return 74; }')
                dispatch = (helper + ' & download_pid=$!; wait "$download_pid" || exit $?;'
                            if parallel else helper + ' || exit $?;')
                flags = '\nNGINX_PAGESPEED=y\n' if helper == 'nginxpgspeedtarball' else '\n'
                result = run(fatal_setup + flags + mocks + '\n' + dispatch + '\necho UNEXPECTED_CONTINUATION', src, 1)
                assert 'Aborting script...' in result.stdout and 'UNEXPECTED_CONTINUATION' not in result.stdout
                assert ('DOWNLOAD_FAILURE' if failure == 'download' else 'TAR_FAILURE') in result.stdout, (helper, failure, parallel, result.stdout, result.stderr)
    for failure in ('download', 'extract'):
        for parallel in ('n', 'y'):
            archive = src / 'failure.tar.gz'
            archive.unlink(missing_ok=True)
            if failure == 'extract':
                archive.write_text('cached archive')
            result = run(fatal_setup + f'''
PARALLEL_MODE={parallel} NGINX_OPENRESTY=n
libressldownload() {{ :; }}; nginxzlibtarball() {{ :; }}
wget() {{ echo DOWNLOAD_FAILURE; return 73; }}
tar() {{ [[ "$1" = -tzf ]] && return 0; echo TAR_FAILURE; return 74; }}
checknginxmodules || exit $?
echo UNEXPECTED_CONTINUATION
''', work, 1)
            assert 'Aborting script...' in result.stdout and 'UNEXPECTED_CONTINUATION' not in result.stdout
    psol_scripts = src / 'pagespeed/scripts'
    psol_scripts.mkdir(parents=True)
    formatter = psol_scripts / 'format_binary_url.sh'
    formatter.write_text('#!/bin/sh\nprintf "https://test.invalid/psol.tar.gz\\n"\n')
    formatter.chmod(0o755)
    for version in ('1.12.34', '1.13.35'):
        for failure in ('download', 'extract'):
            for parallel in (False, True):
                (src / 'failure.tar.gz').write_text('cached archive')
                dispatch = ('nginxpgspeedtarball & child=$!; wait "$child" || exit $?;'
                            if parallel else 'nginxpgspeedtarball || exit $?;')
                result = run(fatal_setup + f'''
NGINX_PAGESPEED=y NGXPGSPEED_VER={version} NGX_PAGESPEEDLINKFILE=failure.tar.gz
FAILURE={failure}
wget() {{ [[ "$FAILURE" = download ]] && {{ echo DOWNLOAD_FAILURE; return 73; }}; return 0; }}
tar() {{ [[ "$1" = -tzf ]] && {{ echo pagespeed/; return 0; }}; [[ "$1" = xzf && "$FAILURE" = extract ]] && {{ echo TAR_FAILURE; return 74; }}; return 0; }}
''' + dispatch + '\necho UNEXPECTED_CONTINUATION', src, 1)
                assert 'Aborting script...' in result.stdout and 'UNEXPECTED_CONTINUATION' not in result.stdout
    print('PASS: actual checklogdetails and selected download/extraction failures return nonzero through serial/background checks')

    initial_functions = '\n'.join(function(downloads, name) for name in ('nginxtarball', 'freenginxtarball'))
    initial_setup = download_setup + '\n' + fatal_setup + '\n' + initial_functions + '''
NGINX_INSTALL=y FREENGINX_INSTALL=y
NGX_LINKFILE=initial.tar.gz FREENGX_LINKFILE=initial.tar.gz
NGX_FANCYINDEXLINKFILE=missing-fancy.tar.gz NGX_MEMCLINKFILE=missing-memc.tar.gz
LIBRESSL_SWITCH=n
wget() { echo DOWNLOAD_FAILURE; return 73; }
'''
    archive = src / 'initial.tar.gz'

    def initial_archive():
        with tarfile.open(archive, 'w:gz') as cached:
            entry = tarfile.TarInfo('initial-source/')
            entry.type = tarfile.DIRTYPE
            entry.mode = 0o755
            cached.addfile(entry)

    for leaf in ('nginxtarball', 'freenginxtarball'):
        sibling = 'freenginxtarball' if leaf == 'nginxtarball' else 'nginxtarball'
        for parallel in ('n', 'y'):
            for failure in ('download', 'extract', 'modules', 'openresty'):
                archive.unlink(missing_ok=True)
                if failure != 'download':
                    initial_archive()
                mocks = f'\nPARALLEL_MODE={parallel}; {sibling}() {{ :; }}\n'
                if failure == 'extract':
                    mocks += 'tar() { [[ "$1" = xzf ]] && return 74; command tar "$@"; };\n'
                if failure == 'openresty':
                    mocks += 'ngxmoduletarball() { :; }; NGINX_OPENRESTY=y;\n'
                else:
                    mocks += 'openrestytarball() { :; };\n'
                result = run(initial_setup + mocks + '\nalldownloads', src, 1)
                assert 'Downloads complete.' not in result.stdout and 'UNEXPECTED_CONTINUATION' not in result.stdout
            initial_archive()
            run(initial_setup + '\nPARALLEL_MODE=' + parallel
                + '; ngxmoduletarball() { :; }; openrestytarball() { :; }; wget() { return 99; }; ' + leaf, src)
    for leaf in ('openssldownload', 'libressldownload'):
        sibling = 'libressldownload' if leaf == 'openssldownload' else 'openssldownload'
        for parallel in ('n', 'y'):
            (src / 'failure.tar.gz').unlink(missing_ok=True)
            result = run(initial_setup + f'''
PARALLEL_MODE={parallel}
nginxtarball() {{ :; }}; freenginxtarball() {{ :; }}; {sibling}() {{ :; }}
phptarball() {{ :; }}
alldownloads
''', src, 1)
            assert 'DOWNLOAD_FAILURE' in result.stdout and 'Downloads complete.' not in result.stdout
    print('PASS: actual initial nginx/FreeNginx/module/OpenResty/OpenSSL/LibreSSL failures cross serial/background dispatch; valid caches succeed')

    site = (REPO / 'tools/sitestatus.sh').read_text()
    site = site[site.index('checkstatus() {'):site.index('case "$1" in')].replace('/usr/local/nginx/conf', str(work))
    maintenance = work / 'sitestatus.conf'
    for action, value in (('son', 0), ('soff', 1)):
        maintenance.write_text(f'default {value};\n')
        result = run(site + '\nCHECK=n; sed() { return 73; }; service() { echo UNEXPECTED_RELOAD; }; ' + action, work, 73)
        assert 'UNEXPECTED_RELOAD' not in result.stdout and maintenance.read_text() == f'default {value};\n'
    print('PASS: actual maintenance edit failures stop before reload')

    pcre = (REPO / 'inc/pcre.inc').read_text()
    wrapper_setup = fatal_setup + '\n' + '\n'.join(
        function(pcre, name) for name in ('pcredir_check', 'pcre_two_dir_check')) + f'''
CENTMINLOGDIR={shlex.quote(str(work))} DT=test
'''
    for wrapper in ('pcredir_check', 'pcre_two_dir_check'):
        for branch in ('missing-directory', 'cached-directory'):
            extracted = src / 'pcre-fixture'
            shutil.rmtree(extracted, ignore_errors=True)
            if branch == 'cached-directory':
                extracted.mkdir()
            for failure in ('download', 'extract'):
                archive = src / 'failure.tar.gz'
                archive.unlink(missing_ok=True)
                archive_cached = branch == 'cached-directory' or failure == 'extract'
                if archive_cached:
                    archive.write_text('cached archive')
                result = run(wrapper_setup + f'''
FAILURE={failure}
wget() {{ touch "$DIR_TMP/fetched"; printf archive > "$DIR_TMP/failure.tar.gz"; [[ "$FAILURE" = download ]] && {{ echo DOWNLOAD_FAILURE; return 73; }}; return 0; }}
tar() {{ [[ "$1" = -tzf ]] && {{ echo pcre-fixture/; [[ -f "$DIR_TMP/fetched" ]] || return {1 if branch == 'cached-directory' else 0}; return 0; }}; echo TAR_FAILURE; return 74; }}
{wrapper} || exit $?
echo UNEXPECTED_CONTINUATION
''', src, 1)
                (src / 'fetched').unlink(missing_ok=True)
                assert 'Aborting script...' in result.stdout and 'UNEXPECTED_CONTINUATION' not in result.stdout
                assert ('DOWNLOAD_FAILURE' if failure == 'download' and (branch == 'cached-directory' or not archive_cached)
                        else 'TAR_FAILURE') in result.stdout, (wrapper, branch, failure, result.stdout)
            archive.write_text('cached archive')
            run(wrapper_setup + '\ntar() { [[ "$1" = -tzf ]] && { echo pcre-fixture/; [[ -f "$DIR_TMP/fetched" ]]; return; }; return 0; }; '
                'wget() { touch "$DIR_TMP/fetched"; }; '
                'tee() { cat >/dev/null; return 74; }; ' + wrapper, src, 1)
            (src / 'fetched').unlink(missing_ok=True)
        with tarfile.open(archive, 'w:gz') as cached:
            entry = tarfile.TarInfo('pcre-fixture/')
            entry.type = tarfile.DIRTYPE
            entry.mode = 0o755
            cached.addfile(entry)
        before = archive.read_bytes()
        run(wrapper_setup + '\nnginxpcretarball() { return 99; }; nginxpcretwotarball() { return 99; }; ' + wrapper, src)
        assert archive.read_bytes() == before
    print('PASS: actual PCRE1/PCRE2 wrappers retain downloader and tee failure across all four branches')

    # The PCRE2 master copy holds only valid archives and never replaces a valid
    # working archive with a bad one.
    good = archive.read_bytes()
    (work / 'pcre-master').mkdir()
    master = work / 'pcre-master' / 'pcre2.tar.gz'
    master_setup = wrapper_setup + f'\nMASTER_PCRETWOLINKFILE={shlex.quote(str(master))}\n'
    for bad_wget in ('return 8', 'printf "<html>" > "$PCRETWOLINKFILE"; return 0'):
        archive.unlink(missing_ok=True)
        result = run(master_setup + f'wget() {{ {bad_wget}; }}; nginxpcretwotarball', src, 1)
        assert not master.exists() and 'failed or invalid archive' in result.stdout, result.stdout
    archive.write_bytes(good)
    master.write_text('<html>')
    run(master_setup + 'wget() { return 99; }; nginxpcretwotarball', src)
    assert archive.read_bytes() == good
    archive.unlink()
    (src / 'good.tar.gz').write_bytes(good)
    run(master_setup + 'wget() { \\cp -f "$DIR_TMP/good.tar.gz" "$PCRETWOLINKFILE"; }; nginxpcretwotarball', src)
    assert master.read_bytes() == good
    archive.unlink()
    run(master_setup + 'wget() { return 99; }; nginxpcretwotarball', src)
    assert archive.read_bytes() == good

    # PCRE2 is fetched exactly when funct_nginxconfigure will build with it.
    for settings, needed in (
            ('NGINX_PCRE_TWO=y', True), ('NGINX_PCRE_TWO=n', False), ('NGINX_PCRE_TWO=y NGINX_MODSECURITY=y', False),
            ('NGINX_PCRE_TWO=y ORESTY_LUANGINX=y', False), ('NGINX_PCRE_TWO=y ORESTY_LUANGINX=y LIBRESSL_SWITCH=y', True),
            ('NGINX_PCRE_TWO=y ngver=1.21.4', False), ('NGINX_PCRE_TWO=y ngver=1.21.5', True),
            ('NGINX_PCRE_TWO=y ngver=1.30.4', True), ('NGINX_PCRE_TWO=y ngver=1.9.15', False),
            ('NGINX_PCRE_TWO=y NGINX_PCREJIT=n', True), ('NGINX_PCRE_TWO=y NGINX_PCRE_DYNAMIC=n', True),
            ('NGINX_PCRE_TWO=y NGINX_PCRE_DYNAMIC=n NGINX_PCREJIT=n', False),
            ('NGINX_PCRE_TWO=y ngver=angie', True), ('NGINX_PCRE_TWO=y NGINX_VERSION=1.20.2', False)):
        run('NGINX_VERSION=1.31.11 NGINX_PCRE_DYNAMIC=y NGINX_PCREJIT=y LIBRESSL_SWITCH=n ORESTY_LUANGINX=n NGINX_MODSECURITY=n\n'
            + settings + '\n' + function(pcre, 'pcre_two_needed') + '\npcre_two_needed', work, 0 if needed else 1)

    # Both places that fetch PCRE2 follow that answer, and menu 4 stops when the fetch fails.
    module_names = re.findall(r'^\s*(\w+tarball)\b', function(downloads, 'ngxmoduletarball'), re.M)
    gate_setup = (fatal_setup + '\nPARALLEL_MODE=n NGINX_OPENRESTY=n LIBRESSL_SWITCH=n\n'
                  + '\n'.join(f'{name}() {{ :; }}' for name in dict.fromkeys(module_names) if name != 'ngxmoduletarball')
                  + '\nnginxpcretwotarball() { echo BULK_FETCH; }; libressldownload() { :; }; nginxzlibtarball() { :; }\n'
                  'openssldownload() { :; }; tar() { return 0; }; wget() { return 0; }\n')
    for needed in (0, 1):
        gate = gate_setup + f'pcre_two_needed() {{ return {needed}; }}\n'
        result = run(gate + 'ngxmoduletarball', src)
        assert ('BULK_FETCH' in result.stdout) == (needed == 0), result.stdout
        result = run(gate + 'ngxmoduletarball() { :; }; pcre_two_dir_check() { echo EARLY_FETCH; return 1; }\nchecknginxmodules',
                     src, 1 if needed == 0 else 0)
        assert ('EARLY_FETCH' in result.stdout) == (needed == 0), result.stdout
    print('PASS: PCRE2 master copy stays valid; PCRE2 is fetched only for builds that use it')

    # The PCRE1 clean-up keeps the runtime library that a restored nginx may load.
    dep = work / 'nginx-dep'
    for name in ('lib/libpcre.so', 'lib/libpcre.so.1', 'lib/libpcre.so.1.2.13', 'lib/libpcre.a', 'lib/libpcre2-8.so.0',
                 'include/pcre.h', 'include/pcre2.h'):
        (dep / name).parent.mkdir(parents=True, exist_ok=True)
        (dep / name).touch()
    cleanup = re.search(r'^    find /usr/local/nginx-dep/.*-delete$', pcre, re.M).group()
    run(cleanup.replace('/usr/local/nginx-dep', str(dep)), work)
    assert sorted(p.name for p in dep.rglob('*') if p.is_file()) == [
        'libpcre.so.1', 'libpcre.so.1.2.13', 'libpcre2-8.so.0', 'pcre2.h']

    # A failed njs clone, tag fetch, checkout or edit stops configure in the original directory.
    njs_blocks = re.findall(r'^      pushd "\$DIR_TMP" \|\| return 1\n      rm -rf njs\n.*?^      popd$',
                            (REPO / 'inc/nginx_configure.inc').read_text(), re.M | re.S)
    assert len(njs_blocks) == 2
    for block in njs_blocks:
        for failure in ('clone', 'fetch', 'checkout', 'sed', 'none'):
            run(f'DIR_TMP={shlex.quote(str(src))} NGINX_NJS_VER=1.0.3\n'
                f'git() {{ [[ "$1" = {failure} ]] && return 9; [[ "$1" = clone ]] && mkdir -p njs; return 0; }}\n'
                f'sed() {{ [[ {failure} != sed ]]; }}\n'
                'block() {\n' + block + '\n}\nbefore=$PWD; block; status=$?\n'
                '[[ "$PWD" = "$before" && ${#DIRSTACK[@]} -eq 1 ]] || exit 99; exit $status', work, 0 if failure == 'none' else 1)
    print('PASS: PCRE1 clean-up keeps the runtime library; njs source failures stop configure')

    compile_helpers = ('source_pcre_two_install', 'nginx_pcreinstall', 'source_pcreinstall')
    compile_setup = '\n'.join(function(pcre, name) for name in compile_helpers) + f'''
DIR_TMP={shlex.quote(str(src))} CENTMINLOGDIR={shlex.quote(str(work))} DT=test
DETECT_NGXVER=1031006 NGINX_PCRE_TWO=y NGINX_PCRE=y PCRE_SOURCEINSTALL=y
NGINX_PCRETWOVER=10.45 PCRE_VERSION=8.45 DROPBOX_SEND=n
export PCRE_TRACE={shlex.quote(str(work / 'pcre-trace'))} CONFIGURE_STATUS=0
cecho() {{ :; }}
find() {{ :; }}
make() {{
  printf '%s\\n' "${{1:-make}}" >> "$PCRE_TRACE"
  [[ "$FAILURE" = make && $# -eq 0 ]] && return 74
  [[ "$FAILURE" = install && "$1" = install ]] && return 75
  return 0
}}
'''
    for tree in ('pcre2-10.45', 'pcre-8.45'):
        directory = src / tree
        directory.mkdir()
        configure = directory / 'configure'
        configure.write_text('#!/bin/sh\nprintf "configure\\n" >> "$PCRE_TRACE"\nexit "$CONFIGURE_STATUS"\n')
        configure.chmod(0o755)
    for helper in compile_helpers:
        for failure in ('configure', 'make', 'install', 'tee'):
            trace = work / 'pcre-trace'
            trace.write_text('')
            mocks = ('\ntee() { cat >/dev/null; return 76; };' if failure == 'tee' else '')
            status = 73 if failure == 'configure' else 0
            run(compile_setup + f'\nFAILURE={failure}; export CONFIGURE_STATUS={status};' + mocks + '\n'
                + helper + ' || exit $?; echo UNEXPECTED_CONTINUATION', src, 1)
            phases = trace.read_text().splitlines()
            if failure == 'configure':
                assert 'make' not in phases and 'install' not in phases
            elif failure == 'make':
                assert 'install' not in phases
    print('PASS: actual PCRE compile helpers stop on configure/make/install/tee failure')

# A failed download that aborts must not report success: a bare `exit` after
# checklogdetails returned cecho's status 0, so menu 5 looked successful.
for name in ('inc/downloads.inc', 'inc/zendopcache_reinstall.inc'):
    source = (REPO / name).read_text()
    assert not re.search(r'^\s*exit #\$ERROR', source, re.M), name
assert not re.search(r'^\s*exit\s*$', (REPO / 'inc/php_upgrade.inc').read_text(), re.M)
print('PASS: download and PHP upgrade aborts exit non-zero')

# Addons that menu 5 runs as separate scripts honour the deferred php-fpm
# restart instead of restarting php-fpm onto a half-updated PHP build.
for name in ('addons/php72-mcrypt.sh', 'addons/php73-mcrypt.sh', 'addons/php74-mcrypt.sh', 'addons/php80-mcrypt.sh', 'addons/ioncube.sh'):
    lines = [line for line in (REPO / name).read_text().splitlines() if 'restart php-fpm' in line and not line.lstrip().startswith('#')]
    assert lines and all('CMM_PHPFPM_RESTART_DEFERRED' in line for line in lines), (name, lines)
assert 'export CMM_PHPFPM_RESTART_DEFERRED=y' in (REPO / 'inc/php_upgrade.inc').read_text()
print('PASS: menu 5 addons defer their php-fpm restart')
