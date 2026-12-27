#!/usr/bin/env python3
"""Optional developer checks for PHP-FPM slot support (inc/php_slot.inc); Python 3.6+.

Checks that the slot hooks in the existing PHP build code are inert when
CMM_PHP_SLOT is unset, and that the slot branches behave as intended. It runs
small extracted shell snippets with stubbed commands and never installs,
builds or changes anything on the host. Centmin Mod installation and
auto-updates never invoke this test suite.

Usage: python3 tools/test-php-slots.py [centminmod-dir]
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("PHP slot tests require assertions; run without Python -O.")

ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
BASH = shutil.which("bash") or "bash"
ENV = {"PATH": os.environ["PATH"], "LC_ALL": "C"}
SLOT = '"${CMM_PHP_SLOT:-}"'
HOOKED = (
    "inc/php_upgrade.inc",
    "inc/php_configure.inc",
    "inc/phpsededit.inc",
    "inc/zendopcache_upgrade.inc",
    "inc/zendopcache_tweaks.inc",
    "inc/libzip.inc",
    "inc/php_pgo_trainer.inc",
)
# the PECL installers a slot build calls (inc/php_slot.inc php_slot_extensions)
INSTALLERS = (
    "inc/igbinary.inc",
    "inc/redis.inc",
    "inc/memcached_install.inc",
    "inc/imagick_install.inc",
    "inc/mailparse.inc",
    "inc/imap.inc",
    "inc/timezonedb.inc",
    "inc/mongodb.inc",
    "inc/swoole.inc",
    "inc/zopfli.inc",
    "inc/compress_php.inc",
    "addons/php72-mcrypt.sh",
    "addons/php73-mcrypt.sh",
    "addons/php74-mcrypt.sh",
    "addons/php80-mcrypt.sh",
    "addons/ioncube.sh",
)
# every ${CMM_*:-default} in existing code must fall back to today's literal
DEFAULTS = {
    "CMM_PHP_CONFIG": "/usr/local/bin/php-config",
    "CMM_PHPFPM_UNIT": "php-fpm",
    "CMM_PHP_INI": "/usr/local/lib/php.ini",
    "CMM_PHPFPM_CONF": "/usr/local/etc/php-fpm.conf",
    "CMM_PHP_PREFIX": "/usr/local",
    "CMM_PHP_SLOT": "",
}
PASSED = []


def ok(name):
    PASSED.append(name)
    print("PASS:", name)


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


def shell(code, **env):
    return subprocess.run([BASH], input=code, encoding="utf-8", stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, env={**ENV, **env})


def block(rel, start, end="fi"):
    """Lines from the one line starting with `start` up to the first line equal to `end`."""
    lines = read(rel).split("\n")
    idx = [i for i, l in enumerate(lines) if l.startswith(start)]
    assert len(idx) == 1, (rel, start, len(idx))
    out = []
    for l in lines[idx[0]:]:
        out.append(l)
        if l == end:
            return "\n".join(out) + "\n"
    raise AssertionError((rel, start, "no end"))


def check_syntax():
    for rel in HOOKED + INSTALLERS:
        r = subprocess.run([BASH, "-n", str(ROOT / rel)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           encoding="utf-8")
        assert r.returncode == 0, (rel, r.stderr)
    # the PECL installers a slot build runs: every slot path falls back to the primary's literal,
    # or to the bare command the line used before (so a primary run is unchanged)
    allowed = {"CMM_PHP_CONFIG": {"/usr/local/bin/php-config", "php-config"}, "CMM_PHP_PREFIX": {"/usr/local"},
               "CMM_PHP_INI": {"/usr/local/lib/php.ini"}, "CMM_PHP_SLOT": {""}}
    for rel in INSTALLERS:
        for var, default in re.findall(r"\$\{(CMM_[A-Z_]+):-([^}]*)\}", read(rel)):
            assert default in allowed.get(var, set()), (rel, var, default)
    ok("bash -n on every hooked file and PECL installer; installer slot paths fall back to the primary's")


def check_defaults():
    seen = set()
    for rel in HOOKED:
        for m in re.finditer(r"\$\{(CMM_[A-Z_]+):-([^}]*)\}", read(rel)):
            name, default = m.groups()
            if name not in DEFAULTS:
                continue  # build settings such as CMM_PHP_OPT_PAIR_READY, not slot paths
            # strip_php_extensions keeps the primary's PATH lookup with a bare php-config fallback
            ok_default = default == DEFAULTS[name] or (rel, name, default) == ("inc/php_configure.inc", "CMM_PHP_CONFIG", "php-config")
            assert ok_default, (rel, name, default)
            seen.add(name)
    assert {"CMM_PHP_CONFIG", "CMM_PHPFPM_UNIT", "CMM_PHP_INI", "CMM_PHPFPM_CONF", "CMM_PHP_PREFIX"} <= seen, seen
    ok("every ${CMM_*:-default} falls back to the primary literal")


def check_guarded_calls():
    calls = 0
    for rel in HOOKED:
        lines = read(rel).split("\n")
        for i, l in enumerate(lines):
            if l.lstrip().startswith("#"):
                continue
            found = len(re.findall(r"\bphp_slot_[a-z_]+\b", l))
            if found:
                calls += found
                prev = lines[i - 1].strip()
                guarded = SLOT in l or prev == f"if [[ -n {SLOT} ]]; then" or prev.startswith(f"if [[ -n {SLOT} && ")
                # the one registry-only helper primary builds call: it acts only on registered slots
                registry_only = "! declare -F php_slot_libs_check >/dev/null || php_slot_libs_check" in l
                assert guarded or registry_only, (rel, i + 1, l)
    libs_check = block(SLOT_INC, "php_slot_libs_check() {", "}")
    assert 'for f in "$PHP_SLOT_REG_DIR"/[0-9][0-9].conf; do' in libs_check and "rm " not in libs_check
    assert calls >= 4, calls
    ok(f"all {calls} php_slot_* calls in existing code are behind a CMM_PHP_SLOT guard")


def check_configure_append():
    lines = [l for l in read("inc/php_configure.inc").split("\n")
             if "../configure --enable-fpm" in l and not l.lstrip().startswith("#")]
    assert len(lines) == 6, len(lines)
    app = re.search(r"\$\{PHP_EXTRAOPTS\}(\$\{CMM_PHP_SLOT:\+[^}]*\$\{CMM_PHP_SLOT\}[^}]*\$\{CMM_PHP_SLOT\}\.d\})", lines[0])
    assert app, lines[0][-200:]
    for l in lines:
        assert l.count("${PHP_EXTRAOPTS}" + app[1]) == 1, l[-200:]
        assert "--prefix" not in l.replace(app[1], ""), "a configure line already sets --prefix"
        assert "${PHPENCHANTOPT}" in l and "--with-enchant" not in l, l[-200:]
    code = f"""PHP_EXTRAOPTS=' --with-xsl'
unset CMM_PHP_SLOT; printf '[%s]\\n' "${{PHP_EXTRAOPTS}}{app[1]}"
CMM_PHP_SLOT=74; printf '[%s]\\n' "${{PHP_EXTRAOPTS}}{app[1]}"
"""
    r = shell(code)
    assert r.returncode == 0, r.stderr
    assert r.stdout.split("\n")[:2] == [
        "[ --with-xsl]",
        "[ --with-xsl --prefix=/usr/local/php74 --with-config-file-scan-dir=/etc/centminmod/php74.d]"], r.stdout
    ok("configure lines: slot prefix and scan dir come last, only when CMM_PHP_SLOT is set")


def check_guard_truth_tables():
    tweaks = [l.strip() for l in read("inc/zendopcache_tweaks.inc").split("\n") if "CENTOS_NINE" in l and SLOT in l]
    assert len(tweaks) == 1, tweaks
    cond = tweaks[0][len("if "):-len("; then")]
    code = "f() { if " + cond + "; then echo fires; else echo skipped; fi; }\n" + "\n".join(
        f"CMM_PHP_SLOT={s} CENTOS_NINE={n} CENTOS_TEN={t} f" for s, n, t in
        (("", 9, ""), ("", "", 10), ("", "", ""), (74, 9, ""), (74, "", 10)))
    r = shell(code)
    assert r.stdout.split() == ["fires", "fires", "skipped", "skipped", "skipped"], r.stdout
    up = read("inc/php_upgrade.inc")
    backup = [l.strip() for l in up.split("\n") if "-oldversion_$DT\" || return $?" in l and "CMM_PHP_INI" in l]
    assert len(backup) == 1 and backup[0].startswith(f"[[ -n {SLOT} && ! -s"), backup
    tmp = tempfile.mkdtemp()
    try:
        empty, full = Path(tmp, "empty.ini"), Path(tmp, "full.ini")
        empty.write_text("")
        full.write_text("memory_limit=1G\n")
        code = "cp() { echo cp; }\nDT=t\n"
        for slot, ini in (("", ""), ("74", str(empty)), ("74", str(full))):
            code += (f"f() {{ CMM_PHP_SLOT='{slot}'; CMM_PHP_INI='{ini}'; "
                     + backup[0].replace("\\cp -f", "cp").replace("/usr/local/lib/php.ini", str(full))
                     + "; echo done; }; f\n")
        r = shell(code)
        assert r.stdout.split() == ["cp", "done", "done", "cp", "done"], r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("guards: huge pages pool and php.ini backup act only as intended")


def check_enchant_block():
    e1 = block("inc/php_configure.inc", "PHPENCHANTOPT=' --with-enchant'")
    prefix = "sar_call() { :; }\n"
    cases = (
        ("CENTOS_TEN=10 PHPVER_ID=70433; pkg-config() { return 1; }; yum() { echo YUM >&2; return 1; }", " --without-enchant", True),
        ("CENTOS_TEN=10 PHPVER_ID=70433; pkg-config() { return 0; }; yum() { echo YUM >&2; }", " --with-enchant", False),
        ("CENTOS_TEN=10 PHPVER_ID=80513; pkg-config() { return 1; }; yum() { echo YUM >&2; }", " --with-enchant", False),
        ("CENTOS_NINE=9 CENTOS_TEN= PHPVER_ID=70433; pkg-config() { return 1; }; yum() { echo YUM >&2; }", " --with-enchant", False),
        ("CENTOS_TEN=10 PHPVER_ID=; pkg-config() { return 1; }; yum() { echo YUM >&2; }", " --with-enchant", False),
        ("export PHPENCHANTOPT=' --bogus'; CENTOS_TEN=10 PHPVER_ID=80513", " --with-enchant", False),
    )
    for setup, want, yum_called in cases:
        r = shell(prefix + setup + "\n" + e1 + "printf '[%s]' \"$PHPENCHANTOPT\"\n")
        assert r.stdout.endswith(f"[{want}]"), (setup, r.stdout, r.stderr)
        assert ("YUM" in r.stderr) == yum_called, (setup, r.stderr)
    ok("E1: EL10 PHP 7.x gets EPEL enchant or --without-enchant; other builds keep --with-enchant")


def check_libzip_remove():
    fn = block("inc/libzip.inc", "libzip_remove() {", "}")
    tmp = tempfile.mkdtemp()
    try:
        so = Path(tmp, "libzip.so.5")
        so.write_text("")
        stubs = ("rm() { echo RM \"$@\"; }\nldconfig() { :; }\nyum() { echo YUM \"$@\"; }\n"
                 f"rpm() {{ echo {so}; }}\nCENTOS_NINE=9; IMAGEMAGICK_SEVEN=n\n")
        r = shell(stubs + fn + "CMM_PHP_SLOT=74 libzip_remove; echo rc=$?\n")
        assert "RM" not in r.stdout and "YUM" not in r.stdout and "rc=0" in r.stdout, r.stdout
        assert "leaving the older libzip in place" in r.stdout, r.stdout
        r = shell(stubs + fn + "unset CMM_PHP_SLOT; libzip_remove\n")
        assert "YUM -y remove libzip libzip-devel" in r.stdout, r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("libzip_remove: a slot build removes nothing; the primary path is unchanged")


def check_lock():
    if not shutil.which("flock"):
        print("SKIP: build lock modes (no flock(1); run on an EL host)")
        return
    tmp = tempfile.mkdtemp()
    try:
        src = read("inc/php_pgo_trainer.inc").replace("/run/centminmod-php-build.lock", f"{tmp}/lock")
        Path(tmp, "t.inc").write_text(src)
        code = f"""source {tmp}/t.inc
php_trainer_lock_build && echo primary-shared
bash -c 'source {tmp}/t.inc; php_trainer_lock_build && echo second-shared'
bash -c 'source {tmp}/t.inc; CMM_PHP_SLOT=74 php_trainer_lock_build 2>/dev/null || echo slot-refused'
php_trainer_unlock_build
bash -c 'source {tmp}/t.inc; CMM_PHP_SLOT=74; php_trainer_lock_build && echo slot-exclusive && bash -c "source {tmp}/t.inc; php_trainer_lock_build 2>/dev/null || echo primary-refused"'
"""
        r = shell(code, CENTOS_NINE="9")
        assert r.stdout.split() == ["primary-shared", "second-shared", "slot-refused", "slot-exclusive",
                                    "primary-refused"], (r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok("build lock: ordinary builds share it on EL9; a slot build takes it exclusive")


SLOT_INC = "inc/php_slot.inc"
STUBS = "cecho() { printf '%s\\n' \"$1\"; }\nboldgreen= boldyellow=\n"
# the slot code runs GNU sed (sed -i without a suffix); macOS needs gsed for those checks
GSED = shutil.which("gsed")
if sys.platform == "darwin" and GSED:
    STUBS += f"sed() {{ {GSED} \"$@\"; }}\n"
GNU_SED = sys.platform != "darwin" or bool(GSED)
# phpslot remove archives with GNU tar --ignore-failed-read; macOS bsdtar needs gtar
GTAR = shutil.which("gtar")
GNU_TAR = sys.platform != "darwin" or bool(GTAR)


def slot_shell(code, **env):
    return shell(STUBS + f"SCRIPT_DIR={ROOT}\nsource {ROOT / SLOT_INC}\n" + code, **env)


def check_slot_wiring():
    r = subprocess.run([BASH, "-n", str(ROOT / SLOT_INC)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       encoding="utf-8")
    assert r.returncode == 0, r.stderr
    for rel in ("centmin.sh", "centmin-cli.sh"):
        src = read(rel)
        assert src.count('source "${SCRIPT_DIR}/inc/php_slot.inc"') == 1, rel
        assert "unset CMM_PHP_SLOT CMM_PHP_SLOT_PREPARED" in src.split("\n", 60)[-1] or \
            "unset CMM_PHP_SLOT CMM_PHP_SLOT_PREPARED" in "\n".join(src.split("\n")[:60]), rel
    cli = read("centmin-cli.sh")
    assert '[[ "${1:-}" = phpupgrade ]] || unset CMM_PHP_SLOT CMM_PHP_SLOT_PREPARED CMM_PHP_SLOT_LOCK_FD' in cli
    assert "unset PHP_SLOT_LOCK_FD" in cli and "CMM_PHP_SLOT_LOCK_FD PHP_SLOT_LOCK_FD" in read("centmin.sh")
    # the extension list and the extensions-only switch reach only the phpslot child build
    assert "CMM_PHP_SLOT_LOCK_FD CMM_PHP_SLOT_EXTS CMM_PHP_SLOT_EXTONLY" in cli
    assert "PHP_SLOT_LOCK_FD CMM_PHP_SLOT_EXTS CMM_PHP_SLOT_EXTONLY" in read("centmin.sh")
    assert '        phpslot)\n        php_slot_main "${@:2}"\n        exit $?\n' in cli
    # phpslot ext (EXTONLY set) skips the CSF, ccache and package setup of the phpupgrade case
    # (ccache only for ext add, which compiles with the "ccache gcc" enable_devtoolset selects)
    assert cli.count('"${CMM_PHP_SLOT_EXTONLY:-n}" = n ) ]]; then\n        ccacheinstall\n') == 1
    # with no ccache, the installers' enable_devtoolset ("ccache gcc") runs a pass-through ccache
    assert "printf '#!/bin/sh\\nexec \"$@\"\\n' > \"$nocache/ccache\"" in read(SLOT_INC) and 'export PATH="$nocache:$PATH"' in read(SLOT_INC)
    # a slot never deletes a swoole_async.ini (menu 5 removes the primary's old one)
    assert 'if [ -z "${CMM_PHP_SLOT:-}" ] && [ -f "${CONFIGSCANDIR}/swoole_async.ini" ]; then' in read("inc/swoole.inc")
    assert cli.count('"${CMM_PHP_SLOT_EXTONLY:-n}" = n ) ]]; then\n        yuminstall\n') == 1
    assert '[[ -n "${CMM_PHP_SLOT:-}" && "${CMM_PHP_SLOT_EXTONLY:-n}" != n ]] || csftweaks' in cli
    # a slot never builds from the memcached 2.2.0 tarball (PHP 8: git, PHP 7: the 3.x release)
    mc_src = read("inc/memcached_install.inc")
    assert '[[ -n "${CMM_PHP_SLOT:-}" ]] || checkmemcachedtar' in mc_src
    # the shared installer builds memcache or memcached for a slot without deleting the other's ini
    assert mc_src.count('[[ -n "${CMM_PHP_SLOT:-}" ]] || rm -rf "${CONFIGSCANDIR}/memcache') == 2
    # the primary's extension autodetection deletes inis its toggles turn off: never in a slot build
    assert '[[ -n "${CMM_PHP_SLOT:-}" ]] || autodetectextensions' in read("inc/php_upgrade.inc")
    # phpslot ext add runs no orphan-ini sweep (it can rename an administrator's zz-*.ini)
    ext_only_fn = read(SLOT_INC).split("php_slot_ext_only() {", 1)[1].split("\n}\n", 1)[0]
    assert "php_ext_orphan_ini_disable" not in ext_only_fn
    # a slot build installs no command line tool and rebuilds no system library for an extension
    # that bundles its own copy (zstd, lz4, lzf, zopfli)
    cp_src = read("inc/compress_php.inc")
    assert '[[ -n "${CMM_PHP_SLOT:-}" ]] || zstdinstall' in cp_src
    assert 'if [[ -z "${CMM_PHP_SLOT:-}" ]]; then\n    pushd "$DIR_TMP"\n    rm -rf lz4 \n' in cp_src
    assert 'if [[ ! -f /usr/bin/lzf && -z "${CMM_PHP_SLOT:-}" ]]; then\n      yum -y -q install liblzf' in cp_src
    assert 'if [[ ! -f /usr/bin/zopfli && -z "${CMM_PHP_SLOT:-}" ]]; then' in read("inc/zopfli.inc")
    # no installer a slot runs names the primary's phpize, php-config, php or scan dir outright
    # (php_ext_zopfli in compress_php.inc has no caller: zopfliinstall builds zopfli)
    for rel in ("inc/mongodb.inc", "inc/swoole.inc", "inc/zopfli.inc", "inc/compress_php.inc", "inc/imap.inc"):
        src = read(rel)
        if "php_ext_zopfli() {" in src:
            head, rest = src.split("php_ext_zopfli() {", 1)
            src = head + rest.split("\n}\n", 1)[1]
        for l in src.split("\n"):
            if l.lstrip().startswith("#"):
                continue
            assert not re.search(r"(?<![-{])/usr/local/bin/(phpize|php-config|php)\b", l), (rel, l)
            assert not re.search(r"(^|[\s;(])(phpize|php) ", l.split("#")[0].strip() + " ") or "CMM_PHP_PREFIX" in l, (rel, l)
    for rel in ("addons/php72-mcrypt.sh", "addons/php73-mcrypt.sh", "addons/php74-mcrypt.sh", "addons/php80-mcrypt.sh", "addons/ioncube.sh"):
        src = read(rel)
        assert "/etc/centminmod/php.d" not in src.replace("if [[ -z \"${CMM_PHP_SLOT:-}\" ]]; then\n  CONFIGSCANDIR='/etc/centminmod/php.d'", "").replace(
            "IONCUBE_PHPCONFIG=php-config IONCUBE_SCANDIR='/etc/centminmod/php.d'", ""), rel
        assert '[[ -n "${CMM_PHP_SLOT:-}" || "$CMM_PHPFPM_RESTART_DEFERRED" = y ]] || systemctl restart php-fpm' in src, rel
    # a slot's PHP configure step installs no libmcrypt (unpinned there); the mcrypt build pins it
    assert 'if [[ -z "${CMM_PHP_SLOT:-}" ]] && [ ! -f /usr/bin/libmcrypt-config ]; then' in read("inc/php_configure.inc")
    # menu 5 and a slot share the libmcrypt install (installed when missing)
    up = read("inc/php_upgrade.inc")
    assert up.count("php_mcrypt_libs() {") == 1 and "if [[ \"$PHP_MCRYPTPECL\" = [yY] ]] && ! php_mcrypt_libs; then" in up
    ok("php_slot.inc is sourced by centmin.sh and centmin-cli.sh; only phpupgrade keeps CMM_PHP_SLOT; ext runs skip package setup")


def check_render():
    tmp = tempfile.mkdtemp()
    try:
        for mem, tpl in ((4000000, "php-fpm.conf"), (1000000, "php-fpm-min.conf")):
            r = slot_shell(f"php_slot_paths 74; slot_conf={tmp}/php-fpm.conf; TOTALMEM={mem}\n"
                           f"php_slot_render_conf && cat {tmp}/php-fpm.conf\n")
            assert r.returncode == 0, (tpl, r.stdout, r.stderr)
            out = r.stdout.split("\n")
            for want in ("pid = /run/php74-fpm/php-fpm.pid", "error_log = /var/log/php74-fpm/www-error.log",
                         "[www74]", "listen = 127.0.0.1:9074", "listen.allowed_clients = 127.0.0.1",
                         "pm.status_path = /phpstatus74", "ping.path = /phpping74",
                         "slowlog = /var/log/php74-fpm/www-slow.log",
                         "php_admin_value[error_log] = /var/log/php74-fpm/www-php.error.log"):
                assert want in out, (tpl, want)
            assert not any("phpfpmd" in l or "/var/log/php-fpm/" in l or l == "[www]" for l in out), tpl
        for mode, detector_rc, setting in (("host", 1, "Nice=-10"), ("docker", 0, "LimitSTACK=2097152")):
            r = slot_shell(f"php_slot_paths 80; slot_unitfile={tmp}/{mode}.service\n"
                           f"php_slot_is_container() {{ return {detector_rc}; }}\n"
                           'php_slot_render_unit 8.0.30 && cat "$slot_unitfile"\n')
            assert r.returncode == 0, (mode, r.stderr)
            unit = r.stdout.splitlines()
            settings = [line for line in unit if line.startswith(("Nice=", "LimitSTACK="))]
            assert settings == [setting], (mode, settings)
            for want in ("Type=forking", "RuntimeDirectory=php80-fpm", "PIDFile=/run/php80-fpm/php-fpm.pid",
                         "ExecStart=/usr/local/php80/sbin/php-fpm --daemonize --fpm-config "
                         "/usr/local/php80/etc/php-fpm.conf --pid /run/php80-fpm/php-fpm.pid",
                         "ExecReload=/bin/kill -USR2 $MAINPID", "KillSignal=SIGQUIT",
                         "Restart=on-failure", "WantedBy=multi-user.target"):
                assert want in unit, (mode, want)
            assert not any("php-fpm.service" in l for l in unit), mode
        r = slot_shell(f"php_slot_paths 80; slot_logrotate={tmp}/lr; php_slot_render_logrotate && cat {tmp}/lr\n")
        assert "/var/log/php80-fpm/*.log {" in r.stdout and "$(cat /run/php80-fpm/php-fpm.pid" in r.stdout, r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("render: slot php-fpm.conf (both templates), systemd unit and logrotate use only slot paths")


def check_admit():
    tmp = tempfile.mkdtemp()
    try:
        for xy in ("81", "83"):
            Path(tmp, f"{xy}.conf").write_text(f"SLOT={xy}\n")
        # an upgrade of a slot whose lib dir links elsewhere (php.ini lives there): refused
        Path(tmp, "elsewhere").mkdir()
        Path(tmp, "php81").mkdir()
        # a stub primary php-config (PHP 8.3) replaces the host's, so the host's own PHP cannot change a result
        Path(tmp, "php-config").write_text("#!/bin/sh\necho 8.3.30\n")
        Path(tmp, "php-config").chmod(0o755)
        Path(tmp, "php82-fpm.service").write_text("Description=PHP 8.2 FastCGI Process Manager (Centmin Mod PHP slot 82)\n")
        Path(tmp, "php84-fpm.service").write_text("Description=someone else's PHP 8.4 service\n")
        Path(tmp, "logrotate-php85").write_text("/var/log/my-php85/*.log {\n}\n")
        # slot prefixes and units live under the temp dir, so a real slot on the host cannot change a result
        base = (f"PHP_SLOT_REG_DIR={tmp}; CMM_PHP_CONFIG={tmp}/php-config; CONFIGSCANBASE=/etc/centminmod; PHP_EXTRAOPTS=''\n"
                "uname() { echo x86_64; }; ss() { :; }; systemctl() { :; }\n"
                "eval \"$(declare -f php_slot_paths | sed '1s/php_slot_paths/php_slot_paths_real/')\"\n"
                f"php_slot_paths() {{ php_slot_paths_real \"$1\" || return 1; slot_prefix={tmp}/php$1; slot_scandir={tmp}/php$1.d; "
                f"slot_ini={tmp}/php$1/lib/php.ini; slot_conf={tmp}/php$1/etc/php-fpm.conf; "
                f"slot_unitfile={tmp}/php$1-fpm.service; slot_logrotate={tmp}/logrotate-php$1; }}\n"
                "try() { ( unset CENTOS_EIGHT CENTOS_NINE CENTOS_TEN; eval \"$1\"; if php_slot_admit \"$2\" \"$3\" >/dev/null 2>&1;"
                " then echo \"$4 ok\"; else echo \"$4 refused\"; fi ); }\n")
        cases = (
            ("CENTOS_EIGHT=8", "add", "7.2.34", "el8-72", "ok"),
            ("CENTOS_EIGHT=8", "add", "7.3.33", "el8-73", "ok"),
            ("CENTOS_EIGHT=8", "add", "7.1.33", "el8-71", "refused"),
            ("CENTOS_NINE=9", "add", "7.3.33", "el9-73", "refused"),
            ("CENTOS_NINE=9", "add", "7.4.33", "el9-74", "ok"),
            ("CENTOS_TEN=10", "add", "7.3.33", "el10-73", "refused"),
            ("CENTOS_TEN=10", "add", "7.4.33", "el10-74", "ok"),
            ("CENTOS_TEN=10", "add", "8.0.30", "el10-80", "ok"),
            ("CENTOS_TEN=10", "add", "8.6.0", "el10-86", "ok"),
            ("CENTOS_TEN=10", "add", "7.5.0", "branch-75", "refused"),
            ("CENTOS_TEN=10", "add", "8.5.0RC1", "rc", "refused"),
            ("CENTOS_TEN=10", "add", "8.5", "no-patch", "refused"),
            ("CENTOS_SEVEN=7", "add", "7.4.33", "el7", "refused"),
            ("CENTOS_NINE=9; uname() { echo aarch64; }", "add", "7.4.33", "arm", "refused"),
            ("CENTOS_NINE=9", "add", "8.1.34", "add-existing", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.1.34", "upgrade-existing", "ok"),
            ("CENTOS_NINE=9", "upgrade", "8.0.30", "upgrade-missing", "refused"),
            ("CENTOS_NINE=9; ss() { echo LISTEN; }", "add", "7.4.33", "port-busy", "refused"),
            ("CENTOS_NINE=9; ss() { return 1; }", "add", "7.4.33", "ss-failed", "refused"),
            ("CENTOS_NINE=9; systemctl() { return 1; }", "add", "7.4.33", "no-systemd", "refused"),
            ("CENTOS_NINE=9", "add", "8.3.31", "primary-branch-add", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.3.31", "primary-branch-upgrade", "ok"),
            ("CENTOS_NINE=9", "add", "8.2.30", "retry-own-unit", "ok"),
            ("CENTOS_NINE=9", "add", "8.4.20", "foreign-unit", "refused"),
            ("CENTOS_NINE=9", "add", "8.5.3", "foreign-logrotate", "refused"),
            ("CENTOS_NINE=9; CMM_PHP_CONFIG=/nonexistent/php-config", "add", "7.4.33", "primary-unknown", "refused"),
            ('CENTOS_NINE=9; PHP_EXTRAOPTS=" --with-xsl --prefix=/opt/x"', "add", "7.4.33", "extraopts-prefix", "refused"),
            ("CENTOS_NINE=9; CONFIGSCANBASE=/opt/cmm", "add", "7.4.33", "scanbase-moved", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.1.34", "linked-lib", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.3.31", "phar-link", "ok"),
            ("CENTOS_NINE=9", "upgrade", "8.3.31", "linked-ini", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.3.31", "hardlinked-ini", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.3.31", "scandir-link", "refused"),
            ("CENTOS_NINE=9", "add", "7.4.33", "add-foreign-scandir", "refused"),
        )
        code = base + "\n".join(f"try '{s}' {m} {v} {name}" for s, m, v, name, _ in cases if name not in ("linked-lib", "phar-link", "linked-ini", "hardlinked-ini", "scandir-link", "add-foreign-scandir")) + "\n"
        # linked-lib runs last, once the link is there; links inside the prefix (bin/phar) are fine,
        # a file link out of it (lib/php.ini to the primary's) is not
        code += f"ln -s {tmp}/elsewhere {tmp}/php81/lib\ntry 'CENTOS_NINE=9' upgrade 8.1.34 linked-lib\n"
        code += (f"mkdir -p {tmp}/php83/bin {tmp}/php83/lib; : > {tmp}/php83/bin/phar.phar; ln -s phar.phar {tmp}/php83/bin/phar\n"
                 "try 'CENTOS_NINE=9' upgrade 8.3.31 phar-link\n"
                 f": > {tmp}/primary-php.ini; ln -s {tmp}/primary-php.ini {tmp}/php83/lib/php.ini\n"
                 "try 'CENTOS_NINE=9' upgrade 8.3.31 linked-ini\n"
                 # a hard link shares the primary's file; a link anywhere in the scan dir is refused
                 f"rm {tmp}/php83/lib/php.ini; ln {tmp}/primary-php.ini {tmp}/php83/lib/php.ini\n"
                 "try 'CENTOS_NINE=9' upgrade 8.3.31 hardlinked-ini\n"
                 f"rm {tmp}/php83/lib/php.ini; mkdir -p {tmp}/php83.d; ln -s {tmp}/primary-php.ini {tmp}/php83.d/zz-opcache-tuning.ini\n"
                 "try 'CENTOS_NINE=9' upgrade 8.3.31 scandir-link\n"
                 # add: a scan dir phpslot did not make (no slot prefix sentinel) is refused
                 f"mkdir -p {tmp}/php74.d\n"
                 "try 'CENTOS_NINE=9' add 7.4.33 add-foreign-scandir\n")
        r = slot_shell(code)
        got = dict(l.split() for l in r.stdout.strip().split("\n"))
        for *_, name, want in cases:
            assert got.get(name) == want, (name, got.get(name), r.stdout, r.stderr)
        # only the exact Description line marks a unit as phpslot's, not the text in a comment
        Path(tmp, "u.service").write_text("# copied from (Centmin Mod PHP slot 80)\nDescription=mine\n")
        r = slot_shell(f"php_slot_paths 80; slot_unitfile={tmp}/u.service; php_slot_unit_ours && echo ours || echo not\n")
        assert r.stdout.strip() == "not", r.stdout
    finally:
        shutil.rmtree(tmp)
    ok(f"admission: {len(cases)} OS/version/registry cases follow the per-OS gate")


def check_icu_restore():
    # yum and rpm are stubs: only libicu-devel counts as installed
    code = ("rpm() { [[ \"$1 $2\" = '-q libicu-devel' ]]; }\nyum() { echo \"yum $*\"; }\n"
            "php_slot_icu_restore libicu73-devel libicu-devel; echo rc=$?\n"
            "php_slot_icu_restore; echo rc=$?\n"
            "yum() { return 1; }; php_slot_icu_restore libicu73-devel; echo rc=$?\n")
    r = slot_shell(code)
    out = r.stdout.strip().split("\n")
    assert out[1] == ("yum -y -q install libicu73-devel --allowerasing --enablerepo=remi --disablerepo=epel "
                      "--disablerepo=mariadb"), out
    assert sum(l.startswith("yum ") for l in out) == 1 and out.count("rc=0") == 3, out
    assert "could not reinstall libicu73-devel" in r.stderr, r.stderr
    # the parent lists the ICU devel packages before the child build and restores them right after
    # it, and from a trap when the build is interrupted
    build = block(SLOT_INC, "php_slot_build() {", "}")
    steps = ["rpm -qa --qf '%{NAME}\\n' 'libicu*-devel'", "trap 'php_slot_build_interrupted 130' INT",
             "trap 'php_slot_build_interrupted 148' TSTP", "trap 'php_slot_build_interrupted 131' QUIT",
             'phpupgrade "$ver"', 'rc=$?\n  php_slot_icu_restore "${PHP_SLOT_TX_ICU[@]}"', "php_slot_activate"]
    pos = [build.find(s) for s in steps]
    assert -1 not in pos and pos == sorted(pos), (pos, build)
    handler = block(SLOT_INC, "php_slot_build_interrupted() {", "}")
    hpos = [handler.find(s) for s in ("trap '' $PHP_SLOT_SIGS", 'php_slot_paths "$PHP_SLOT_TX_XY"',
                                      'php_slot_icu_restore "${PHP_SLOT_TX_ICU[@]}"')] + [handler.rfind('exit "${1:-130}"')]
    assert -1 not in hpos and hpos == sorted(hpos), handler
    ok("ICU restore: an ICU headers package the slot build erased is reinstalled after the build or an interrupt")


def build_env(tmp, child_rc, activate_rc, active=False, child_extra="", activate_body=None, live=True):
    """php_slot_build with every step stubbed except its snapshot, rollback and interrupt logic."""
    pfx, scan = Path(tmp, "php74"), Path(tmp, "php74.d")
    for d in (pfx / "sbin", pfx / "bin", scan):
        d.mkdir(parents=True, exist_ok=True)
    (pfx / "sbin" / "php-fpm").write_text("old build\n")
    (pfx / "sbin" / "php-fpm").chmod(0o755)
    # the live slot's php reports the recorded version, or does not run at all
    (pfx / "bin" / "php").write_text("#!/bin/sh\ncase \"$*\" in *PHP_VERSION_ID*) echo 70432 ;; *) echo 7.4.32 ;; esac\n" if live else "#!/bin/sh\nexit 1\n")
    (pfx / "bin" / "php").chmod(0o755)
    (scan / "zendopcache.ini").write_text("old ini\n")
    (Path(tmp, "74.conf")).write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\n")
    child = Path(tmp, "centmin-cli.sh")
    # the stub child installs a new build over the slot, then exits with child_rc
    child.write_text(f"#!/bin/sh\necho 'new build' > {pfx}/sbin/php-fpm\necho 'new ini' > {scan}/zendopcache.ini\n"
                     f"{child_extra}\nexit {child_rc}\n")
    child.chmod(0o755)
    activate = activate_body if activate_body is not None else f"return {activate_rc};"
    return (f"SCRIPT_DIR={tmp}; PHP_SLOT_REG_DIR={tmp}; CENTMINLOGDIR={tmp}/logs\n"
            "eval \"$(declare -f php_slot_paths | sed '1s/php_slot_paths/php_slot_paths_real/')\"\n"
            f"php_slot_paths() {{ php_slot_paths_real \"$1\" || return 1; slot_prefix={pfx}; slot_scandir={scan}; "
            f"slot_reg={tmp}/$1.conf; slot_unitfile={tmp}/php$1-fpm.service; }}\n"
            "php_slot_admit() { php_slot_paths 74; }; php_slot_lock() { :; }; php_slot_prepare() { :; }\n"
            "rpm() { :; }; php_slot_render_unit() { :; }; php_slot_healthy() { :; }\n"
            "php_slot_add_cleanup() { echo add-cleanup; }\n"
            f"systemctl() {{ [[ \"$1\" = is-active ]] && return {0 if active else 1}; echo \"systemctl $*\"; }}\n"
            f"php_slot_activate() {{ {activate} }}\n")


def check_remove():
    tmp = tempfile.mkdtemp()
    try:
        t = Path(tmp)
        ngx = t / "nginx"
        for d in ("conf.d", "wpincludes/b.test", "sites"):
            (ngx / d).mkdir(parents=True)
        for f in ("php74.conf", "php74-wpsc.conf"):
            (ngx / f).write_text("# generated by centmin-cli.sh phpslot from php.conf\nfastcgi_pass 127.0.0.1:9074;\n")
        a, b = ngx / "conf.d" / "a.test.conf", ngx / "wpincludes" / "b.test" / "wpsecure_b.test.conf"
        a.write_text("server {\n  include  /usr/local/nginx/conf/php74.conf ;\n}\n")
        b.write_text("location ~ x {\tinclude\t/usr/local/nginx/conf/php74-wpsc.conf;\n}\n")
        (ngx / "conf.d" / "c.test.conf").write_text("  #include /usr/local/nginx/conf/php74.conf;\n")
        (ngx / "conf.d" / "d.test.conf-20261129").write_text("  include /usr/local/nginx/conf/php74.conf;\n")
        pfx = t / "php74"
        (pfx / "etc").mkdir(parents=True)
        (pfx / ".centminmod-phpslot").write_text("Centmin Mod PHP slot 74\n")
        (pfx / "etc" / "php-fpm.conf").write_text("[www74]\n")
        (t / "php74.d").mkdir()
        (t / "74.conf").write_text("SLOT=74\nVERSION=7.4.33\nPORT=9074\n")
        (t / "php74-fpm.service").write_text("Description=PHP 7.4 FastCGI Process Manager (Centmin Mod PHP slot 74)\n")
        (t / "php84-fpm.service").write_text("Description=someone else's service\n")
        (t / "82.conf").write_text("SLOT=82\nVERSION=8.2.30\nPORT=9082\n")
        (t / "php82-fpm.service").write_text("Description=PHP 8.2 edited by hand\n")
        # DIR_TMP: remove deletes the slot's PECL build dir under it, never the host's /svr-setup
        env = (f"PHP_SLOT_NGINX={ngx}; PHP_SLOT_REG_DIR={t}; CENTMINLOGDIR={t}/logs; DIR_TMP={t}\n"
               "eval \"$(declare -f php_slot_paths | sed '1s/php_slot_paths/php_slot_paths_real/')\"\n"
               f"php_slot_paths() {{ php_slot_paths_real \"$1\" || return 1; slot_prefix={t}/php$1; slot_scandir={t}/php$1.d; "
               f"slot_conf={t}/php$1/etc/php-fpm.conf; slot_ini={t}/php$1/lib/php.ini; slot_unitfile={t}/php$1-fpm.service; "
               f"slot_logrotate={t}/logrotate-php$1; slot_logdir={t}/log-php$1; slot_reg={t}/$1.conf; }}\n"
               "php_slot_lock() { :; }; php_slot_ports_apply() { :; }; php_libs_lock_warn() { :; }\n"
               # php82-fpm runs; every other unit is stopped
               "systemctl() { if [[ \"$1\" = is-active ]]; then [[ \"${*: -1}\" = php82-fpm ]] && return 0; "
               "[[ \"$2\" = --quiet ]] || echo inactive; return 3; fi; echo \"systemctl $*\"; }\n"
               # nginx -T prints every file under sites/, and php74.conf when a sites file includes it,
               # directly or through a wildcard
               f"nginx() {{ [[ \"$1\" = -T ]] || return 0; local f; for f in {ngx}/sites/*.conf; do [[ -f \"$f\" ]] || continue; "
               "echo \"# configuration file $f:\"; cat \"$f\"; done; "
               f"if grep -qsE 'php7(4|[?])[.]conf' {ngx}/sites/*.conf && [[ -f {ngx}/php74.conf ]]; then "
               f"echo \"# configuration file {ngx}/php74.conf:\"; cat {ngx}/php74.conf; fi; }}\n")
        # 1. includes written with extra spaces or tabs keep the slot; comments and backup copies do not
        r = slot_shell(env + "php_slot_remove 74; echo rc=$?\n")
        assert "rc=1" in r.stdout and str(a) in r.stderr and str(b) in r.stderr, (r.stdout, r.stderr)
        assert "c.test.conf" not in r.stderr and "d.test.conf-20261129" not in r.stderr, r.stderr
        a.unlink()
        b.unlink()
        # 2. a wildcard include of the slot's files, outside conf.d: nginx -T shows nginx loads them
        (ngx / "sites" / "x.conf").write_text("include /usr/local/nginx/conf/php7?.conf;\n")
        r = slot_shell(env + "php_slot_remove 74; echo rc=$?\n")
        assert "rc=1" in r.stdout and "php74.conf (a slot 74 include nginx loads)" in r.stderr, (r.stdout, r.stderr)
        assert (ngx / "php74.conf").is_file() and (t / "74.conf").is_file(), "clones or registry lost"
        (ngx / "sites" / "x.conf").unlink()
        # 2b. a direct fastcgi_pass to the slot port anywhere nginx loads; commented, quoted text and
        # another port do not count
        (ngx / "sites" / "legacy.conf").write_text("location /old { add_header X \"#\"; fastcgi_pass 127.0.0.1:9074; }\n")
        (ngx / "sites" / "quiet.conf").write_text("# fastcgi_pass 127.0.0.1:9074;\nreturn 200 \"127.0.0.1:9074;\";\nfastcgi_pass 127.0.0.1:90741;\n")
        r = slot_shell(env + "php_slot_remove 74; echo rc=$?\n")
        assert "rc=1" in r.stdout and "legacy.conf" in r.stderr and "quiet.conf" not in r.stderr, (r.stdout, r.stderr)
        assert "passes PHP to 127.0.0.1:9074" in r.stderr, r.stderr
        (ngx / "sites" / "legacy.conf").unlink()
        # 3. a failed archive, or one that cannot be read back, removes nothing
        for stub in ("tar() { return 2; }\n", "tar() { if [[ \"$1\" = czf ]]; then : > \"$2\"; return 0; fi; return 2; }\n"):
            r = slot_shell(env + stub + "php_slot_remove 74; echo rc=$?\n")
            assert "rc=1" in r.stdout and "nothing was removed" in r.stderr, (stub, r.stdout, r.stderr)
            assert (ngx / "php74.conf").is_file() and pfx.is_dir() and (t / "74.conf").is_file()
        # 4. a lone unit file that phpslot did not write is not a slot, and is left alone
        r = slot_shell(env + "php_slot_remove 84; echo rc=$?\n")
        assert "rc=1" in r.stdout and "there is no PHP slot 84" in r.stderr and (t / "php84-fpm.service").is_file()
        # 4b. a registered slot whose unit is no longer phpslot's and is running: refused
        r = slot_shell(env + "php_slot_remove 82; echo rc=$?\n")
        assert "rc=1" in r.stdout and "was not made by phpslot and php82-fpm is running" in r.stderr, (r.stdout, r.stderr)
        # 5a. a service that does not stop: nothing else goes, and it is enabled again
        r = slot_shell(env + "systemctl() { if [[ \"$1\" = is-active ]]; then echo active; return 0; fi; echo \"systemctl $*\"; }\n"
                       "php_slot_remove 74; echo rc=$?\n")
        assert "rc=1" in r.stdout and "could not stop php74-fpm (state: active)" in r.stderr, (r.stdout, r.stderr)
        assert "systemctl enable --quiet php74-fpm" in r.stdout, r.stdout
        assert pfx.is_dir() and (t / "74.conf").is_file() and (ngx / "php74.conf").is_file()
        # 5. a clean removal: archive, service, prefix, scan dir, clones, registry, the unit's drop-in
        # dir next to the unit file, the PECL build dir and the marker
        (t / "php74-fpm.service.d").mkdir()
        (t / "phpslot74-ext").mkdir()
        (t / "phpslot74-nocache").mkdir()
        (t / ".74.tx").write_text("SLOT=74\n")
        # an unfinished upgrade's copies hold the last good settings: they go into the archive
        (t / "php74.d.phpslot-prev").mkdir()
        (t / "php74.d.phpslot-prev" / "zz-good.ini").write_text("memory_limit=256M\n")
        r = slot_shell(env + "php_slot_remove 74; echo rc=$?\n")
        assert "rc=0" in r.stdout and "systemctl disable --now --quiet php74-fpm" in r.stdout, (r.stdout, r.stderr)
        arch = list((t / "logs" / "phpslot").glob("php74-removed-*.tar.gz"))
        assert arch, "no archive"
        # the refused removals before this one may have written their own archives: read the newest
        listing = subprocess.run(["tar", "tzf", str(sorted(arch)[-1])], stdout=subprocess.PIPE, encoding="utf-8").stdout
        assert "php74.d.phpslot-prev/zz-good.ini" in listing and ".74.tx" in listing, listing
        for gone in (pfx, t / "php74.d", t / "74.conf", t / "php74-fpm.service", ngx / "php74.conf", ngx / "php74-wpsc.conf",
                     t / "php74-fpm.service.d", t / "phpslot74-ext", t / "phpslot74-nocache", t / ".74.tx", t / "php74.d.phpslot-prev"):
            assert not gone.exists(), gone
    finally:
        shutil.rmtree(tmp)
    ok("remove: in-use includes (also wildcard ones) and slot backends anywhere nginx loads keep the slot; "
       "failed archives, foreign running units and failed stops remove nothing")


def check_rollback():
    tmp = tempfile.mkdtemp()
    try:
        for child_rc, activate_rc, name in ((1, 0, "failed build"), (0, 1, "failed start")):
            r = slot_shell(build_env(tmp, child_rc, activate_rc) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
            assert "rc=0" not in r.stdout, (name, r.stdout)
            assert Path(tmp, "php74", "sbin", "php-fpm").read_text() == "old build\n", (name, r.stdout, r.stderr)
            assert Path(tmp, "php74.d", "zendopcache.ini").read_text() == "old ini\n", name
            assert "back on its previous PHP 7.4.32 build" in r.stdout, (name, r.stdout)
            assert "systemctl restart php74-fpm" in r.stdout, (name, r.stdout)
            assert not Path(tmp, "php74.phpslot-prev").exists() and not Path(tmp, "php74.d.phpslot-prev").exists()
        r = slot_shell(build_env(tmp, 0, 0) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "rc=0" in r.stdout and Path(tmp, "php74", "sbin", "php-fpm").read_text() == "new build\n", r.stdout
        assert not Path(tmp, "php74.phpslot-prev").exists(), "snapshot left behind after a good upgrade"
        prev = Path(tmp, "php74.phpslot-prev")
        # a running unit: a failed start restarts it onto the restored build; a failure before the
        # restart, or a failed build, does not
        r = slot_shell(build_env(tmp, 0, 1, active=True, activate_body="PHP_SLOT_RESTARTED=y; return 1;") +
                       "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "systemctl restart php74-fpm" in r.stdout and "back on its previous PHP 7.4.32" in r.stdout, r.stdout
        r = slot_shell(build_env(tmp, 0, 1, active=True) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "systemctl restart" not in r.stdout and "back on its previous PHP 7.4.32" in r.stdout, r.stdout
        r = slot_shell(build_env(tmp, 1, 0, active=True) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "systemctl restart" not in r.stdout and "back on its previous PHP 7.4.32" in r.stdout, r.stdout
        # copies an earlier upgrade left: dropped when the live slot runs its recorded version...
        prev.mkdir()
        Path(tmp, "php74.d.phpslot-prev").mkdir()
        r = slot_shell(build_env(tmp, 0, 0) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "rc=0" in r.stdout and not prev.exists(), (r.stdout, r.stderr)
        # ...and kept, with the upgrade refused, when the live slot does not run
        prev.mkdir()
        r = slot_shell(build_env(tmp, 0, 0, live=False) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "rc=1" in r.stdout and "stopped before its copy" in r.stderr and prev.is_dir(), (r.stdout, r.stderr)
        assert Path(tmp, "php74", "sbin", "php-fpm").read_text() == "old build\n", "upgrade ran over an unrestored slot"
        shutil.rmtree(prev)
        # Ctrl-C during the child build: the slot comes back and the command stops with 130
        r = slot_shell(build_env(tmp, 0, 0, child_extra="kill -INT $PPID") + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert r.returncode == 130 and "rc=" not in r.stdout, (r.returncode, r.stdout, r.stderr)
        assert Path(tmp, "php74", "sbin", "php-fpm").read_text() == "old build\n" and not prev.exists(), r.stdout
        # Ctrl-C once the upgrade is recorded: the new build stays, the copies go
        r = slot_shell(build_env(tmp, 0, 0, activate_body="PHP_SLOT_COMMITTED=y; kill -INT $$; return 0;") +
                       "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert r.returncode == 130 and "back on its previous" not in r.stdout, (r.returncode, r.stdout)
        assert Path(tmp, "php74", "sbin", "php-fpm").read_text() == "new build\n" and not prev.exists()
        # Ctrl-Z and Ctrl-\\ during the child build roll back too, with their own exit status
        for sig, code in (("TSTP", 148), ("QUIT", 131), ("TERM", 143)):
            r = slot_shell(build_env(tmp, 0, 0, child_extra=f"kill -{sig} $PPID") + "trap 'exit 1' TSTP\n"
                           "php_slot_build upgrade 7.4.33; echo rc=$?\n")
            assert r.returncode == code and "back on its previous PHP 7.4.32" in r.stdout, (sig, r.returncode, r.stdout, r.stderr)
            assert Path(tmp, "php74", "sbin", "php-fpm").read_text() == "old build\n" and not prev.exists(), sig
        # a signal while the registry is written: ignored, so the build is either recorded or not
        r = slot_shell(build_env(tmp, 0, 0, activate_body="php_slot_write_registry() { echo VERSION=7.4.33 > $slot_reg; kill -INT $$; }; "
                                 "php_slot_commit 7.4.33; echo committed=$PHP_SLOT_COMMITTED; return 0;") +
                       "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "committed=y" in r.stdout and "rc=0" in r.stdout, (r.returncode, r.stdout, r.stderr)
        # an interrupt inside a helper with its own local slot_* (another slot's): the handler
        # still works on this slot's paths
        other = Path(tmp, "php73.phpslot-prev")
        other.mkdir()
        r = slot_shell(build_env(tmp, 0, 0, activate_body="PHP_SLOT_COMMITTED=y; f() { local slot_prefix=" + str(Path(tmp, "php73")) +
                                 " slot_scandir=" + str(Path(tmp, "php73.d")) + "; kill -TERM $$; }; f; return 0;") +
                       "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert r.returncode == 143 and other.is_dir() and not prev.exists(), (r.returncode, r.stdout, r.stderr)
        other.rmdir()
        # copies left with no recorded version are kept and restore commands are printed per copy
        Path(tmp, "74.conf").write_text("SLOT=74\nPORT=9074\n")
        prev.mkdir()
        r = slot_shell("eval \"$(declare -f build_env_unused 2>/dev/null)\"\n" + build_env(tmp, 0, 0).replace(
            'write_text("SLOT=74', 'x') + "printf 'SLOT=74\\nPORT=9074\\n' > " + str(Path(tmp, "74.conf")) +
            "\nphp_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "rc=1" in r.stdout and f"rm -rf {Path(tmp, 'php74')} && mv {prev} {Path(tmp, 'php74')}" in r.stderr, (r.stdout, r.stderr)
        assert "php74.d &&" not in r.stderr and prev.is_dir(), r.stderr
        shutil.rmtree(prev)
        # Ctrl-C during an add: its service is taken out again
        r = slot_shell(build_env(tmp, 0, 0, child_extra="kill -INT $PPID") + "php_slot_build add 7.4.33; echo rc=$?\n")
        assert r.returncode == 130 and "add-cleanup" in r.stdout, (r.returncode, r.stdout, r.stderr)
        # a centmin-cli.sh trap set before the build is back afterwards
        r = slot_shell(build_env(tmp, 0, 0) + "trap 'echo mine' TSTP HUP\nphp_slot_build upgrade 7.4.33 >/dev/null; trap -p HUP TSTP\n")
        assert "trap -- 'echo mine' SIGHUP" in r.stdout and "trap -- 'echo mine' SIGTSTP" in r.stdout, r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("upgrade rollback: a failed build or start restores the slot; stale copies, interrupts and caller traps handled")


def check_ext_list():
    tmp = tempfile.mkdtemp()
    try:
        scan, reg = Path(tmp, "php74.d"), Path(tmp, "74.conf")
        scan.mkdir()
        pre = f"PHP_SLOT_REG_DIR={tmp}\nphp_slot_paths 74; slot_scandir={scan}; slot_reg={reg}\n"
        reg.write_text("SLOT=74\nVERSION=7.4.33\nPORT=9074\nEXTENSIONS=igbinary redis\n")
        r = slot_shell(pre + "php_slot_ext_change add memcached; php_slot_ext_change remove redis\n"
                       "php_slot_ext_change add redis || echo refused-add\n"
                       "php_slot_ext_change remove imagick || echo refused-remove\n")
        assert r.stdout.split("\n")[:4] == ["igbinary redis memcached", "igbinary", "refused-add", "refused-remove"], (r.stdout, r.stderr)
        assert "already has redis" in r.stderr and "does not have imagick" in r.stderr, r.stderr
        reg.write_text("SLOT=74\nEXTENSIONS=redis\n")
        r = slot_shell(pre + "x=$(php_slot_ext_change remove redis); echo \"[$x] $?\"\n")
        assert r.stdout.strip() == "[] 0", r.stdout
        # a hand-edited second EXTENSIONS line does not make a second list: the last one counts
        reg.write_text("SLOT=74\nEXTENSIONS=redis\nEXTENSIONS=imagick\n")
        r = slot_shell(pre + "php_slot_ext_recorded\n")
        assert r.stdout == "imagick\n", repr(r.stdout)
        # one space between names, whatever separates them; a bare EXTENSIONS line is not a list
        reg.write_text("SLOT=74\nEXTENSIONS=igbinary\tredis  memcache\nEXTENSIONS\n")
        r = slot_shell(pre + "php_slot_ext_recorded\n")
        assert r.stdout == "igbinary redis memcache\n", repr(r.stdout)
        # a name phpslot does not build (a marker word, a value with '=') is an unreadable list
        for bad in ("@toggles", "@togglesBAD redis", "redis=x", "redis bogus"):
            reg.write_text(f"SLOT=74\nEXTENSIONS={bad}\n")
            r = slot_shell(pre + "php_slot_ext_recorded; echo rc=$?; php_slot_ext_change add igbinary; echo rc=$?\n")
            assert r.stdout.split("\n")[-3:] == ["rc=2", "rc=1", ""] and "is not a PECL extension phpslot builds" in r.stderr, (bad, r.stdout, r.stderr)
            assert "could not read the EXTENSIONS list" in r.stderr, r.stderr
        # a slot registered before phpslot built extensions: the scan dir decides, in build order
        reg.write_text("SLOT=74\nVERSION=7.4.33\nPORT=9074\n")
        (scan / "redis.ini").write_text("extension=redis.so\n")
        (scan / "zendopcache.ini").write_text("zend_extension=opcache.so\n")
        r = slot_shell(pre + "php_slot_ext_recorded || echo unrecorded; php_slot_ext_enabled; php_slot_ext_change add igbinary\n")
        assert r.stdout.split("\n")[:3] == ["unrecorded", "redis", "igbinary redis"], r.stdout
        # an ini a build set aside (<name>.ini.missing-so) is a seed of the next upgrade, never recorded as enabled
        (scan / "swoole.ini.missing-so").write_text("extension=swoole.so\n")
        r = slot_shell(pre + "php_slot_ext_enabled; php_slot_ext_enabled parked\n")
        assert r.stdout.split("\n")[:2] == ["redis", "redis swoole"], r.stdout
        # ...but an ext change records it with the rest, and can take it out
        r = slot_shell(pre + f"php_slot_ext_change add igbinary; php_slot_ext_change remove swoole; php_slot_ext_inifile {scan} swoole; "
                       f"php_slot_ext_inifile {scan} redis; php_slot_ext_inifile {scan} imagick || echo none\n")
        assert r.stdout.split("\n")[:5] == ["igbinary redis swoole", "redis", f"{scan}/swoole.ini.missing-so", f"{scan}/redis.ini", "none"], r.stdout
        (scan / "swoole.ini.missing-so").unlink()
        # the registry records what the scan dir enables and keeps ADDED
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nADDED=2026-01-01T00:00:00Z\n")
        (scan / "mailparse.ini").write_text("extension=mailparse.so\n")
        r = slot_shell(pre + "php_slot_write_registry 7.4.33 && cat \"$slot_reg\"\n")
        assert "VERSION=7.4.33\n" in r.stdout and "ADDED=2026-01-01T00:00:00Z\n" in r.stdout, r.stdout
        assert "EXTENSIONS=redis mailparse\n" in r.stdout, r.stdout
        # an empty list is recorded, and read back as empty rather than unrecorded
        for f in scan.glob("*.ini"):
            f.unlink()
        r = slot_shell(pre + "php_slot_write_registry 7.4.33; x=$(php_slot_ext_recorded) && echo \"recorded[$x]\"\n")
        assert "recorded[]" in r.stdout, (r.stdout, r.stderr)
        # the list the child built and checked is recorded as it is, whatever the scan dir holds
        r = slot_shell(pre + "PHP_SLOT_TX_RECORD='igbinary redis'; php_slot_write_registry 7.4.33 && cat \"$slot_reg\"\n")
        assert "EXTENSIONS=igbinary redis\n" in r.stdout, r.stdout
        r = slot_shell(pre + "PHP_SLOT_TX_RECORD=; php_slot_write_registry 7.4.33 && cat \"$slot_reg\"\n")
        assert "EXTENSIONS=\n" in r.stdout, r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("slot PECL extension list: registry EXTENSIONS, scan dir fallback, add/remove in build order")


def check_imap_primary():
    # menu 5's PECL imap installer before any build: PHP 8.3 and older and a thread-safe PHP get
    # none and lose the imap.ini it wrote (marker on the first line); a hand-made one stays
    tmp = tempfile.mkdtemp()
    try:
        pfx, scan = Path(tmp, "php"), Path(tmp, "php.d")
        (pfx / "bin").mkdir(parents=True)
        scan.mkdir()
        (pfx / "bin" / "php-config").write_text('#!/bin/sh\ncase "$1" in --version) echo "$VER" ;; --vernum) echo "$VERNUM" ;; esac\n')
        (pfx / "bin" / "php").write_text("#!/bin/sh\n[ \"$1 $2 $3\" = '-n -r echo PHP_ZTS;' ] && echo \"${ZTS:-0}\"\n")
        for f in (pfx / "bin").iterdir():
            f.chmod(0o755)
        ini = scan / "imap.ini"
        marker = re.search(r"^PHPIMAP_INI_MARKER='([^']+)'$", read("inc/imap.inc"), re.M).group(1)
        ours = marker + "\nextension=imap.so\n"
        code = (f"source {ROOT / 'inc/imap.inc'}\n"
                "phpimap_devel_install() { echo SIDE-EFFECT; return 1; }\n"
                f"PHP_INSTALL=y PHPIMAP=y CMM_PHP_PREFIX={pfx} CMM_PHP_CONFIG={pfx}/bin/php-config CONFIGSCANDIR={scan}\n"
                "phpimap_pecl_install; echo rc=$?\n")
        zts84, php83 = dict(VER="8.4.15", VERNUM="80415", ZTS="1"), dict(VER="8.3.30", VERNUM="80330")
        for label, text, env, kept, msg in (
                ("ZTS removes ours", ours, zts84, False, "thread-safe (ZTS)"),
                ("ZTS keeps hand-made", "extension=imap.so\n", zts84, True, "thread-safe (ZTS)"),
                ("8.3 removes ours", ours, php83, False, "builds imap in"),
                ("marker not on line 1 is hand-made", "extension=imap.so\n" + ours, php83, True, "")):
            ini.write_text(text)
            r = slot_shell(code, **env)
            assert "rc=0" in r.stdout and "SIDE-EFFECT" not in r.stdout and ini.exists() == kept and msg in r.stdout, \
                (label, r.stdout, r.stderr)
        # a non-ZTS PHP 8.4 goes on to the build (the stubbed dependency step stands in for it)
        ini.unlink()
        r = slot_shell(code, VER="8.4.15", VERNUM="80415", ZTS="0")
        assert "SIDE-EFFECT" in r.stdout and "uw-imap-devel is not installed" in r.stdout and not ini.exists(), (r.stdout, r.stderr)
        # initial installs report no failed extension for a thread-safe PHP's skipped imap
        for rel in ("centmin.sh", "centmin-cli.sh"):
            assert ('if phpimap_zts; then\n  phpimap_pecl_install || return $?\nelse\n'
                    '  php_ext_optional imap "$PHPIMAP" phpimap_pecl_install || return $?\nfi\n') in read(rel), rel
    finally:
        shutil.rmtree(tmp)
    ok("PECL imap: no build and no Centmin imap.ini on PHP 8.3 and older or a thread-safe PHP; hand-made imap.ini kept")


def check_extensions():
    tmp = tempfile.mkdtemp()
    try:
        scan, extdir, pfx, log = Path(tmp, "php74.d"), Path(tmp, "php74", "lib", "ext"), Path(tmp, "php74"), Path(tmp, "calls")
        for d in (scan, extdir, pfx / "bin"):
            d.mkdir(parents=True)
        cfg = pfx / "bin" / "php-config"
        cfg.write_text('#!/bin/sh\ncase "$1" in --version) echo "${VER:-7.4.33}" ;; --vernum) echo "${VERNUM:-70433}" ;; --configure-options) echo "${CFGOPTS:-}" ;; esac\n')
        # the addon scripts php_slot_mcrypt checks for (php_slot_addon itself is stubbed below)
        Path(tmp, "cmm", "addons").mkdir(parents=True)
        for v in ("72", "73", "74", "80"):
            Path(tmp, "cmm", "addons", f"php{v}-mcrypt.sh").write_text("#!/bin/sh\n")
            Path(tmp, "cmm", "addons", f"php{v}-mcrypt.sh").chmod(0o755)
        cfg.chmod(0o755)
        # php -r CODE -- NAME: extension_loaded() is false for the names in BADLOAD, php fails
        # (255) for those in FATAL, and NEEDSO=a:b makes a load only while b.so is there
        php = pfx / "bin" / "php"
        # php -m lists Core plus the names in MODS that load (PHP_M_FATAL=y: php -m fails); in MODS
        # and NEEDSO an underscore stands for a space in a module name (ionCube_Loader)
        php.write_text(("#!/bin/sh\n"
                        "loads() {\n"
                        "  case \" $FATAL \" in *\" $1 \"*) return 255 ;; esac\n"
                        "  case \" $BADLOAD \" in *\" $1 \"*) return 3 ;; esac\n"
                        "  for d in $NEEDSO; do [ \"$(echo \"${d%%:*}\" | tr _ ' ')\" = \"$1\" ] && [ ! -e \"EXTDIR/${d#*:}.so\" ] && return 3; done\n"
                        "  return 0\n}\n"
                        "if [ \"$1\" = -m ]; then\n  [ \"$PHP_M_FATAL\" != y ] || exit 255\n"
                        "  echo '[PHP Modules]'; echo 'PHP Warning:  PHP Startup: Unable to load x'; echo Core\n"
                        "  for m in $MODS; do m=$(echo \"$m\" | tr _ ' '); loads \"$m\" && echo \"$m\"; done\n  echo; echo '[Zend Modules]'; exit 0\nfi\n"
                        "[ \"$1 $2 $3\" != '-n -r echo PHP_ZTS;' ] || { echo \"${ZTS:-0}\"; exit 0; }\n"
                        "[ \"$1 $3\" = '-r --' ] || exit 64\n"
                        "loads \"$4\"; rc=$?\n[ \"$rc\" != 3 ] || echo \"cannot load $4\"\nexit $rc\n").replace("EXTDIR", str(extdir)))
        php.chmod(0o755)
        stubs = (f"php_extension_dir() {{ echo {extdir}; }}\n"
                 "inst() {\n  local n=$1; shift\n"
                 f"  echo \"$n mu=$PHPMUVER mv=$PHPMVER vid=$PHPVER_ID pie=$PHP_PIE_INSTALL tmp=${{DIR_TMP##*/}} ig=$PHPREDIS_IGBINARY git=$REDISPHP_GIT mc=$PHP_MEMCACHE/$PHP_MEMCACHED igi=$IGBINARY_INSTALL\" >> {log}\n"
                 "  [[ \" $FAIL \" != *\" $n \"* ]] || return 1\n"
                 "  for e; do [[ \" $SKIP \" = *\" $e \"* ]] || echo \"extension=$e.so\" > \"$CONFIGSCANDIR/$e.ini\"; done\n}\n"
                 "funct_igbinaryinstall() { inst igbinary igbinary; }; redisinstall() { inst redis redis; }\n"
                 "funct_memcachedreinstall() { local l=(); [[ $PHP_MEMCACHE = y ]] && l+=(memcache); "
                 "[[ $PHP_MEMCACHED = y ]] && l+=(memcached); inst memcached-installer \"${l[@]}\"; }\n"
                 "imagickinstall() { inst imagick imagick; }; mailparseinstall() { inst mailparse mailparse; }\n"
                 "phpimap_pecl_install() { inst imap imap; }\n"
                 "phptimezonedb_install() { inst timezonedb timezonedb; }\n"
                 "mongodbinstall() { inst mongodb mongodb; }; swooleinstall() { inst swoole swoole; }; zopfliinstall() { inst zopfli zopfli; }\n"
                 "php_ext_brotli() { inst brotli brotli; }; php_ext_lzfour() { inst lz4 lz4; }; php_ext_lzf() { inst lzf lzf; }; php_ext_zstd() { inst zstd zstd; }\n"
                 "php_mcrypt_libs() { [[ \" $FAIL \" != *\" libmcrypt \"* ]]; }\n"
                 "php_slot_addon() { case \"$1\" in *-mcrypt.sh) inst \"${1##*/} $2\" mcrypt ;; */ioncube.sh) inst ioncube.sh ioncube ;; esac; }\n"
                 f"CM_INSTALLDIR={tmp}/cmm CMM_PHP_SLOT=74 CMM_PHP_CONFIG={cfg} CMM_PHP_PREFIX={pfx} CONFIGSCANDIR={scan} slot_scandir={scan} DIR_TMP={tmp}/svr\n"
                 "PHPMUVER=8.5 PHPMVER=8.5 REDISPHP_GIT=n PHPREDIS_IGBINARY=y\n"
                 "IGBINARY_INSTALL=y PHPREDIS=y PHP_MEMCACHE=n PHP_MEMCACHED=y PHPIMAGICK=n PHPMAILPARSE=y PHPTIMEZONEDB=n\n")

        def run(code, **env):
            if log.exists():
                log.unlink()
            r = slot_shell(stubs + code + "\necho rc=$?\necho \"after mu=$PHPMUVER tmp=${DIR_TMP##*/} redis=$PHPREDIS\"\n", **env)
            return r, (log.read_text().strip().split("\n") if log.exists() else [])

        def inis():
            return sorted(p.name for p in scan.glob("*.ini"))

        # no list from the parent: the menu 5 toggles, built in order with the slot's PHP version
        r, calls = run("unset CMM_PHP_SLOT_EXTS; php_slot_extensions")
        assert "rc=0" in r.stdout, (r.stdout, r.stderr)
        assert [c.split()[0] for c in calls] == ["igbinary", "redis", "memcached-installer", "mailparse"], calls
        assert calls[1] == "redis mu=7.4 mv=7.4 vid=70433 pie=n tmp=phpslot74-ext ig=y git=n mc=n/y igi=y", calls
        assert inis() == ["igbinary.ini", "mailparse.ini", "memcached.ini", "redis.ini"], inis()
        assert "PECL extensions built: igbinary redis memcached mailparse" in r.stdout, r.stdout
        # the installers' inputs are locals: the caller's values are back afterwards
        assert "after mu=8.5 tmp=svr redis=y" in r.stdout, r.stdout
        # a list: a phpslot extension (with its <name>.ini) no longer wanted goes with its .so; a
        # .so with no <name>.ini (another ini loads it) stays, as do other inis and wanted .so;
        # redis builds without igbinary when igbinary is not wanted
        (extdir / "igbinary.so").write_text("x")
        (scan / "igbinary.ini").write_text("extension=igbinary.so\n")
        (extdir / "imagick.so").write_text("x")
        (extdir / "redis.so").write_text("x")
        (scan / "zendopcache.ini").write_text("zend_extension=opcache.so\n")
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="redis")
        assert "rc=0" in r.stdout and calls == ["redis mu=7.4 mv=7.4 vid=70433 pie=n tmp=phpslot74-ext ig=n git=n mc=n/n igi=n"], (calls, r.stderr)
        # the slot's own list: an igbinary.ini not in it was added by hand after phpslot built, so it stays
        assert {"igbinary.ini", "redis.ini", "zendopcache.ini"} <= set(inis()) and "igbinary.ini is not in the slot's EXTENSIONS list" in r.stdout, (inis(), r.stdout)
        assert (extdir / "igbinary.so").exists() and (extdir / "redis.so").exists() and (extdir / "imagick.so").exists()
        # a build from the settings: phpslot's igbinary (toggle off) goes with its .so
        r, calls = run("unset CMM_PHP_SLOT_EXTS; IGBINARY_INSTALL=n PHP_MEMCACHED=n PHPMAILPARSE=n; php_slot_extensions")
        assert "rc=0" in r.stdout and inis() == ["redis.ini", "zendopcache.ini"] and not (extdir / "igbinary.so").exists(), (inis(), r.stdout)
        (extdir / "imagick.so").unlink()
        # the slot's own list must name only extensions phpslot builds (a hand-edited registry)
        for bad in ("redis bogus", "redis\r", "@togglesBAD", "redis @toggles"):
            r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS=bad)
            assert "rc=1" in r.stdout and "in its extension list is not a PECL extension" in r.stdout + r.stderr and calls == [], (bad, r.stdout)
        # names separated by a tab are still two names
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="igbinary\tredis")
        assert "rc=0" in r.stdout and [c.split()[0] for c in calls] == ["igbinary", "redis"], (calls, r.stdout)
        (scan / "igbinary.ini").unlink()
        # the per-slot build dir starts empty every run (a truncated download never carries over)
        Path(tmp, "svr", "phpslot74-ext").mkdir(parents=True, exist_ok=True)
        Path(tmp, "svr", "phpslot74-ext", "stale.tgz").write_text("x")
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="redis")
        assert "rc=0" in r.stdout and not Path(tmp, "svr", "phpslot74-ext", "stale.tgz").exists(), r.stdout
        # memcache and memcached come from one installer run (a strict list keeps the inis it does
        # not name, so start from phpslot's state: none but the OPcache ini)
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="memcached memcache")
        assert [c.split()[0] for c in calls] == ["memcached-installer"] and calls[0].endswith("mc=y/y igi=n"), calls
        assert inis() == ["memcache.ini", "memcached.ini", "zendopcache.ini"], inis()
        # PHP 8.6 uses the redis release, as a menu 5 build does
        r, calls = run("CMM_PHP_SLOT=86; php_slot_extensions", CMM_PHP_SLOT_EXTS="redis", VER="8.6.0", VERNUM="80600")
        assert calls == ["redis mu=8.6 mv=8.6 vid=80600 pie=n tmp=phpslot86-ext ig=n git=n mc=n/n igi=n"], calls
        # PHP 8.6: memcache builds by default (pecl-memcache 8.6 release)
        (scan / "memcache.ini").unlink()
        r, calls = run("CMM_PHP_SLOT=86; php_slot_extensions", CMM_PHP_SLOT_EXTS="memcache", VER="8.6.0", VERNUM="80600")
        assert "rc=0" in r.stdout and "memcache is not built" not in r.stdout + r.stderr and [c.split()[0] for c in calls] == ["memcached-installer"] and " mc=y/" in calls[0], (calls, r.stdout)
        if (scan / "memcache.ini").exists():
            (scan / "memcache.ini").unlink()
        # at/above PHPMEMCACHE_MAXVERNUM: best effort (a new slot: no memcache.ini yet) says so and
        # builds memcached alone, a list refuses it
        r, calls = run("CMM_PHP_SLOT=86; unset CMM_PHP_SLOT_EXTS; PHP_MEMCACHE=y; PHPMEMCACHE_MAXVERNUM=80600; php_slot_extensions", VER="8.6.0", VERNUM="80600")
        assert "rc=0" in r.stdout and "memcache is not built for PHP 8.6" in r.stdout and "built without memcache" not in r.stdout, r.stdout
        assert [c for c in calls if c.startswith("memcached-installer")] == ["memcached-installer mu=8.6 mv=8.6 vid=80600 pie=n tmp=phpslot86-ext ig=y git=n mc=n/y igi=y"], calls
        r, calls = run("CMM_PHP_SLOT=86; PHPMEMCACHE_MAXVERNUM=80600; php_slot_extensions", CMM_PHP_SLOT_EXTS="memcache", VER="8.6.0", VERNUM="80600")
        assert "rc=1" in r.stdout and "memcache is not built for PHP 8.6" in r.stdout + r.stderr and calls == [], (calls, r.stdout)
        # imap: PHPIMAP=y is a PECL build from PHP 8.4, after mailparse with the toggle on...
        r, calls = run("CMM_PHP_SLOT=84; unset CMM_PHP_SLOT_EXTS; PHPIMAP=y; php_slot_extensions", VER="8.4.15", VERNUM="80415")
        assert "rc=0" in r.stdout and [c.split()[0] for c in calls][-2:] == ["mailparse", "imap"] and "imap.ini" in inis(), (calls, r.stdout)
        assert calls[-1] == "imap mu=8.4 mv=8.4 vid=80415 pie=n tmp=phpslot84-ext ig=y git=n mc=n/y igi=y", calls
        (scan / "imap.ini").unlink()
        # ...but never on a thread-safe (ZTS) PHP, read from PHP_ZTS: best effort leaves it out, a
        # slot's own list refuses it; --enable-zts=no is no ZTS build
        r, calls = run("CMM_PHP_SLOT=84; unset CMM_PHP_SLOT_EXTS; PHPIMAP=y; php_slot_extensions", VER="8.4.15", VERNUM="80415", ZTS="1")
        assert "rc=0" in r.stdout and "imap" not in [c.split()[0] for c in calls] and "thread-safe (ZTS)" in r.stdout, (calls, r.stdout)
        r, calls = run("CMM_PHP_SLOT=84; php_slot_extensions", CMM_PHP_SLOT_EXTS="imap", VER="8.4.15", VERNUM="80415", ZTS="1")
        assert "rc=1" in r.stdout and "thread-safe (ZTS)" in r.stdout + r.stderr and calls == [], (calls, r.stdout)
        r, calls = run("CMM_PHP_SLOT=84; php_slot_extensions", CMM_PHP_SLOT_EXTS="imap", VER="8.4.15", VERNUM="80415", CFGOPTS="--enable-fpm --enable-zts=no")
        assert "rc=0" in r.stdout and [c.split()[0] for c in calls] == ["imap"], (calls, r.stdout, r.stderr)
        (scan / "imap.ini").unlink()
        # the phpslot ext parent has no CMM_PHP_PREFIX: it reads the slot's own php
        for zts, want in (("1", "rc=0"), ("0", "rc=1")):
            r, calls = run(f"unset CMM_PHP_PREFIX CMM_PHP_CONFIG; slot_prefix={pfx}; php_slot_ext_unsupported imap 80415 8.4", ZTS=zts)
            assert want in r.stdout and ("thread-safe (ZTS)" in r.stdout) == (zts == "1"), (zts, r.stdout, r.stderr)
        # ...and PHP 7.4-8.3 build imap in: a registered slot's toggles neither build it nor take
        # the built-in module for one built by hand
        reg = Path(tmp, "slot74.reg")
        reg.write_text("VERSION=7.4.33\n")
        r, calls = run(f"unset CMM_PHP_SLOT_EXTS; PHPIMAP=y; slot_reg={reg}; php_slot_extensions")
        assert "rc=0" in r.stdout and "imap" not in [c.split()[0] for c in calls] and "imap is there" not in r.stdout, (calls, r.stdout)
        # a hand-made imap.ini there is never phpslot's: not seeded, listed, built or deleted
        (scan / "imap.ini").write_text("extension=imap.so\n")
        (extdir / "imap.so").write_text("x")
        r, calls = run(f"unset CMM_PHP_SLOT_EXTS; PHPIMAP=y; slot_reg={reg}; php_slot_extensions")
        assert "rc=0" in r.stdout and "imap" not in [c.split()[0] for c in calls], (calls, r.stdout)
        assert (scan / "imap.ini").exists() and (extdir / "imap.so").exists(), (inis(), r.stdout)
        r, calls = run("echo \"e74=$(slot_xy=74; php_slot_ext_enabled)\"; echo \"e84=$(slot_xy=84; php_slot_ext_enabled)\"")
        m74, m84 = re.search(r"^e74=(.*)$", r.stdout, re.M), re.search(r"^e84=(.*)$", r.stdout, re.M)
        assert m74 and m84, r.stdout
        e74, e84 = m74.group(1).split(), m84.group(1).split()
        assert "imap" not in e74 and "imap" in e84, r.stdout
        # ...nor recorded: a hand-edited EXTENSIONS=imap below 8.4 is dropped, not built or removed
        reg.write_text("VERSION=7.4.33\nEXTENSIONS=redis imap\n")
        r, calls = run(f"slot_reg={reg}; echo \"r74=$(slot_xy=74; php_slot_ext_recorded)\"; echo \"r84=$(slot_xy=84; php_slot_ext_recorded)\"")
        assert "r74=redis\n" in r.stdout and "r84=redis imap\n" in r.stdout, r.stdout
        (scan / "imap.ini").unlink()
        (extdir / "imap.so").unlink()
        reg.unlink()
        # a slot's own list naming imap below PHP 8.4 is refused, as is ext add
        r, calls = run("CMM_PHP_SLOT=83; php_slot_extensions", CMM_PHP_SLOT_EXTS="imap", VER="8.3.30", VERNUM="80330")
        assert "rc=1" in r.stdout and "imap is not a PECL build for PHP 8.3" in r.stdout + r.stderr and calls == [], (calls, r.stdout)
        r, calls = run("php_slot_ext_unsupported imap 80330 8.3; echo s=$?; php_slot_ext_unsupported imap 80400 8.4; echo s=$?")
        assert "s=0" in r.stdout and r.stdout.count("s=1") == 1, r.stdout
        # a load check where php itself fails (status 255) is not "not loaded": the build stops
        r, calls = run("unset CMM_PHP_SLOT_EXTS; php_slot_extensions", FATAL="mailparse")
        assert "rc=1" in r.stdout and "could not check that mailparse loads" in r.stdout + r.stderr, r.stdout
        # php-config must report the slot's branch: its version chooses the sources
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="redis", VER="8.3.10", VERNUM="80310")
        assert "rc=1" in r.stdout and "not a PHP release of slot 74" in r.stdout + r.stderr and calls == [], r.stdout
        # an installer that skips (no ini): reported with the retry hint in a build from the toggles...
        r, calls = run("unset CMM_PHP_SLOT_EXTS; PHPIMAGICK=y; php_slot_extensions", SKIP="imagick")
        assert "rc=0" in r.stdout and "not built: imagick" in r.stdout and "built without imagick" in r.stdout, r.stdout
        # ...and a failure for the slot's own list, which must not lose an extension it had
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="imagick mailparse", SKIP="imagick")
        assert "rc=1" in r.stdout and "imagick was not built: see the reason above" in r.stdout + r.stderr, r.stdout
        # an installer that exits (a download helper's exit 1) ends only itself: best effort goes on...
        r, calls = run("unset CMM_PHP_SLOT_EXTS; PHPTIMEZONEDB=y; mailparseinstall() { exit 1; }; php_slot_extensions")
        assert "rc=0" in r.stdout and calls[-1].startswith("timezonedb ") and "built without mailparse" in r.stdout, (calls, r.stdout)
        # ...and the slot's own list fails at that extension
        r, calls = run("mailparseinstall() { exit 1; }; php_slot_extensions", CMM_PHP_SLOT_EXTS="mailparse timezonedb")
        assert "rc=1" in r.stdout and "the mailparse extension build failed" in r.stdout + r.stderr and calls == [], (calls, r.stdout)
        # memcached fails after memcache built: best effort keeps memcache (no memcached-only retry,
        # whose PHP_MEMCACHE=n would delete memcache.ini as the real installer does); the slot's
        # own list names the pair
        mc = ("funct_memcachedreinstall() { echo run >> \"$DIR_TMP/../mc-runs\"; if [[ $PHP_MEMCACHE = y ]]; then "
              "echo extension=memcache.so > \"$CONFIGSCANDIR/memcache.ini\"; else rm -f \"$CONFIGSCANDIR/memcache.ini\"; fi; return 1; }; ")
        if Path(tmp, "svr", "mc-runs").exists():
            Path(tmp, "svr", "mc-runs").unlink()
        r, calls = run("unset CMM_PHP_SLOT_EXTS; PHP_MEMCACHE=y; " + mc + "php_slot_extensions")
        assert "rc=0" in r.stdout and "memcache.ini" in inis() and "memcached.ini" not in inis(), (inis(), r.stdout)
        assert Path(tmp, "svr", "mc-runs").read_text() == "run\n", Path(tmp, "svr", "mc-runs").read_text()
        assert "the memcache/memcached extension build failed" in r.stdout and "built without memcached" in r.stdout and "built without memcache " not in r.stdout + " ", r.stdout
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="memcache memcached", FAIL="memcached-installer")
        assert "rc=1" in r.stdout and "the memcache/memcached extension build failed" in r.stdout + r.stderr, r.stdout
        # memcache fails before memcached is tried: memcached gets a run of its own and is kept
        r, calls = run("unset CMM_PHP_SLOT_EXTS; PHP_MEMCACHE=y; funct_memcachedreinstall() { [[ $PHP_MEMCACHE = y ]] && return 1; "
                       "echo extension=memcached.so > \"$CONFIGSCANDIR/memcached.ini\"; }; php_slot_extensions")
        assert "rc=0" in r.stdout and "memcached.ini" in inis() and "memcache.ini" not in inis(), (inis(), r.stdout)
        assert "built without memcache " in r.stdout + " " and "built without memcached" not in r.stdout, r.stdout
        # a one-extension installer that fails is left out even when its ini was written and it loads
        r, calls = run("unset CMM_PHP_SLOT_EXTS; redisinstall() { echo extension=redis.so > \"$CONFIGSCANDIR/redis.ini\"; return 1; }; php_slot_extensions")
        assert "rc=0" in r.stdout and "redis.ini" not in inis() and "built without redis" in r.stdout, (inis(), r.stdout)
        # an extension dir that resolves outside the slot prefix through a link is refused, and
        # nothing is made through the link first
        Path(tmp, "outside").mkdir(exist_ok=True)
        (pfx / "lib" / "linked").symlink_to(Path(tmp, "outside"))
        for d in ("linked", "linked/new/api"):
            r, calls = run(f"php_extension_dir() {{ echo {pfx}/lib/{d}; }}; php_slot_extensions", CMM_PHP_SLOT_EXTS="redis")
            assert "rc=1" in r.stdout and "is not the slot's own" in r.stdout + r.stderr and calls == [], (calls, r.stdout)
        assert not Path(tmp, "outside", "new").exists()
        # a registered slot built from the settings: a module that is there with no <name>.ini
        # (built and loaded some other way) is left as it is, not rebuilt or dropped
        Path(tmp, "74.conf").write_text("SLOT=74\n")
        (extdir / "imagick.so").write_text("mine")
        nothing_loads = "igbinary redis memcache memcached imagick mailparse timezonedb"
        r, calls = run(f"slot_reg={tmp}/74.conf; PHPIMAGICK=y; php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles", SKIP="imagick", BADLOAD=nothing_loads)
        assert "rc=0" in r.stdout and "imagick" not in [c.split()[0] for c in calls] and (extdir / "imagick.so").read_text() == "mine", (calls, r.stdout)
        assert "imagick is there but was not built by phpslot" in r.stdout and "built without imagick" not in r.stdout, r.stdout
        # ...unless the parent named it (it had imagick.ini when the parent looked): phpslot's own
        r, calls = run(f"slot_reg={tmp}/74.conf; PHPIMAGICK=y; php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles imagick", BADLOAD=nothing_loads.replace("imagick ", ""))
        assert "rc=0" in r.stdout and "imagick" in [c.split()[0] for c in calls], (calls, r.stdout)
        # a module that loads with no <name>.ini and no .so in the extension dir (an absolute path
        # in another ini) is not phpslot's either
        (extdir / "imagick.so").unlink()
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        r, calls = run(f"slot_reg={tmp}/74.conf; PHPIMAGICK=y; php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles", BADLOAD=nothing_loads.replace("imagick ", ""))
        assert "rc=0" in r.stdout and "imagick" not in [c.split()[0] for c in calls] and "imagick is there" in r.stdout, (calls, r.stdout)
        (extdir / "imagick.so").write_text("mine")
        # a new slot (no registry): what is in its prefix is phpslot's own, so it is built
        r, calls = run("PHPIMAGICK=y; php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles")
        assert "rc=0" in r.stdout and "imagick" in [c.split()[0] for c in calls], (calls, r.stdout)
        (extdir / "imagick.so").unlink()
        # a failed igbinary turns igbinary off for redis, so redis does not retry it and still builds
        r, calls = run("unset CMM_PHP_SLOT_EXTS; php_slot_extensions", FAIL="igbinary")
        assert "rc=0" in r.stdout and calls[1].startswith("redis ") and calls[1].endswith("ig=n git=n mc=n/y igi=n"), (calls, r.stdout)
        assert "redis.ini" in inis() and "built without igbinary" in r.stdout, (inis(), r.stdout)
        # a slot registered before phpslot built extensions: the toggles plus what it already enables, best effort
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles imagick", FAIL="imagick")
        assert "rc=0" in r.stdout and "imagick" in [c.split()[0] for c in calls] and "built without imagick" in r.stdout, (calls, r.stdout)
        # the extension dir and scan dir must be the slot's own before anything is deleted
        r, calls = run(f"php_extension_dir() {{ echo {tmp}/primary-ext; }}; php_slot_extensions", CMM_PHP_SLOT_EXTS="redis")
        assert "rc=1" in r.stdout and "is not the slot's own" in r.stdout + r.stderr and calls == [], (calls, r.stdout)
        r, calls = run(f"slot_scandir={tmp}/other.d; php_slot_extensions", CMM_PHP_SLOT_EXTS="redis")
        assert "rc=1" in r.stdout and "is not the slot's own" in r.stdout + r.stderr, r.stdout
        # from the toggles (best effort): a failed or unloadable extension is left out
        r, calls = run("unset CMM_PHP_SLOT_EXTS; PHP_MEMCACHE=y; php_slot_extensions", FAIL="redis memcached-installer")
        assert "rc=0" in r.stdout and [c.split()[0] for c in calls] == ["igbinary", "redis", "memcached-installer", "memcached-installer", "mailparse"], (calls, r.stdout)
        assert inis() == ["igbinary.ini", "mailparse.ini", "zendopcache.ini"], inis()
        assert "built without redis" in r.stdout and "built without memcached" in r.stdout, r.stdout
        assert "built: igbinary mailparse; not built: redis memcache memcached" in r.stdout, r.stdout
        r, calls = run("unset CMM_PHP_SLOT_EXTS; php_slot_extensions", BADLOAD="mailparse")
        assert "rc=0" in r.stdout and "mailparse.ini" not in inis() and "built without mailparse" in r.stdout, (inis(), r.stdout)
        # the slot's own list: a failed build stops at that extension
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="redis mailparse", FAIL="redis")
        assert "rc=1" in r.stdout and "the redis extension build failed" in r.stdout + r.stderr, (r.stdout, r.stderr)
        assert [c.split()[0] for c in calls] == ["redis"], calls
        # a built extension that does not load fails the build
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="redis mailparse", BADLOAD="mailparse")
        assert "rc=1" in r.stdout and "mailparse was built but does not load: cannot load mailparse" in r.stdout + r.stderr, r.stdout
        # an empty list builds nothing and empties the build dir; the inis it does not list stay
        (extdir / "mailparse.so").write_text("x")
        Path(tmp, "svr", "phpslot74-ext").mkdir(parents=True, exist_ok=True)
        before = inis()
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="")
        assert "rc=0" in r.stdout and calls == [] and inis() == before, (calls, inis(), before)
        assert not Path(tmp, "svr", "phpslot74-ext").exists() and (extdir / "mailparse.so").exists()
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        for f in extdir.glob("*.so"):
            f.unlink()
        # timezonedb is optional for a slot's list too (as for the primary): it never stops the build
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="mailparse timezonedb", FAIL="timezonedb")
        assert "rc=0" in r.stdout and "timezonedb is not built this time" in r.stdout and "mailparse.ini" in inis() and "timezonedb.ini" not in inis(), (r.stdout, inis())
        # a hand-built check where php itself fails (status 255) stops the build rather than reading as absent
        r, calls = run(f"slot_reg={tmp}/74.conf; PHPIMAGICK=y; php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles", FATAL="imagick")
        assert "rc=1" in r.stdout and "could not check whether imagick is already loaded" in r.stdout + r.stderr, r.stdout
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        # ext remove takes one extension out with no rebuild; it must stop loading and the kept ones must still load
        def staged():
            (scan / "redis.ini").write_text("extension=redis.so\n")
            (extdir / "redis.so").write_text("x")
        staged()
        r, calls = run("php_slot_ext_remove_files redis", CMM_PHP_SLOT_EXTS="igbinary", BADLOAD="redis")
        assert "rc=0" in r.stdout and "removed redis" in r.stdout and calls == [], (calls, r.stdout, r.stderr)
        assert "redis.ini" not in inis() and not (extdir / "redis.so").exists(), inis()
        # still loading once its ini is gone (another ini loads the .so): refused with the .so kept
        staged()
        r, calls = run("php_slot_ext_remove_files redis", CMM_PHP_SLOT_EXTS="igbinary")
        assert "rc=1" in r.stdout and "redis still loads from another file" in r.stdout + r.stderr, r.stdout
        assert (extdir / "redis.so").exists(), "the .so went before the probe"
        # php that fails to run is not 'not loaded'
        staged()
        r, calls = run("php_slot_ext_remove_files redis", CMM_PHP_SLOT_EXTS="", FATAL="redis")
        assert "rc=1" in r.stdout and "could not check that redis no longer loads" in r.stdout + r.stderr, r.stdout
        assert (extdir / "redis.so").exists()
        # a module that loaded before and not after: refused, a kept extension or one built by hand
        for kept, mods in (("igbinary", "igbinary redis"), ("", "igbinary redis")):
            staged()
            r, calls = run("php_slot_ext_remove_files redis", CMM_PHP_SLOT_EXTS=kept, MODS=mods, BADLOAD="redis", NEEDSO="igbinary:redis")
            assert "rc=1" in r.stdout and "igbinary no longer loads without redis" in r.stdout + r.stderr, (kept, r.stdout)
        # one that did not load before is only reported: two broken extensions never block each other
        staged()
        r, calls = run("php_slot_ext_remove_files redis", CMM_PHP_SLOT_EXTS="igbinary", MODS="igbinary redis", BADLOAD="redis igbinary")
        assert "rc=0" in r.stdout and "igbinary does not load now, before redis is removed" in r.stdout, r.stdout
        assert not (extdir / "redis.so").exists()
        # php -m that fails is not an empty module list
        staged()
        r, calls = run("php_slot_ext_remove_files redis", CMM_PHP_SLOT_EXTS="", BADLOAD="redis", PHP_M_FATAL="y")
        assert "rc=1" in r.stdout and "could not list its loaded modules" in r.stdout + r.stderr and (extdir / "redis.so").exists(), r.stdout
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        for f in extdir.glob("*.so"):
            f.unlink()
        # the other menu 5 extensions follow their toggles too, in build order; mcrypt runs the
        # addon of the slot's branch with "menu"; ionCube is checked as "ionCube Loader" (so a
        # BADLOAD of "ioncube" does not stop it); swoole has no fixed release for PHP 7.4
        only_new = "IGBINARY_INSTALL=n PHPREDIS=n PHP_MEMCACHED=n PHPMAILPARSE=n; "
        new_on = "PHPMONGODB=y PHPSWOOLE=y PHPZOPFLI=y PHP_BROTLI=y PHP_LZFOUR=y PHP_LZF=y PHP_ZSTD=y PHP_MCRYPTPECL=y PHPIONCUBE=y; "
        r, calls = run("unset CMM_PHP_SLOT_EXTS; " + only_new + new_on + "php_slot_extensions", BADLOAD="ioncube")
        assert "rc=0" in r.stdout, (r.stdout, r.stderr)
        assert [c.split()[0] for c in calls] == ["mongodb", "zopfli", "brotli", "lz4", "lzf", "zstd", "php74-mcrypt.sh", "ioncube.sh"], calls
        assert calls[6].split()[1] == "menu" and calls[0].startswith("mongodb mu=7.4 mv=7.4 vid=70433 pie=n tmp=phpslot74-ext"), calls
        assert "swoole is not built for PHP 7.4: the releases with the upload file deletion fix" in r.stdout, r.stdout
        assert "PECL extensions built: mongodb zopfli brotli lz4 lzf zstd mcrypt ioncube" in r.stdout, r.stdout
        assert inis() == ["brotli.ini", "ioncube.ini", "lz4.ini", "lzf.ini", "mcrypt.ini", "mongodb.ini", "zendopcache.ini", "zopfli.ini", "zstd.ini"], inis()
        # the installers' toggles are locals: the caller's stay as they were
        r, calls = run("PHPMONGODB=a PHP_MCRYPTPECL=b PHPIONCUBE=c; php_slot_extensions; s=$?; "
                       "echo \"toggles $PHPMONGODB/$PHP_MCRYPTPECL/$PHPIONCUBE\"; (exit $s)", CMM_PHP_SLOT_EXTS="mongodb")
        assert "toggles a/b/c\n" in r.stdout and "rc=0" in r.stdout and calls[0].startswith("mongodb "), (calls, r.stdout)
        # an ionCube loader that does not load is not built (the check uses its module name)
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="ioncube", BADLOAD="ionCube Loader")
        assert "rc=1" in r.stdout and "ioncube was built but does not load" in r.stdout + r.stderr, r.stdout
        # no libmcrypt (and none installable): best effort leaves mcrypt out, the slot's own list fails
        r, calls = run("unset CMM_PHP_SLOT_EXTS; " + only_new + "PHP_MCRYPTPECL=y; php_slot_extensions", FAIL="libmcrypt")
        assert "rc=0" in r.stdout and calls == [] and "built without mcrypt" in r.stdout, (calls, r.stdout)
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="mcrypt", FAIL="libmcrypt")
        assert "rc=1" in r.stdout and "the mcrypt extension build failed" in r.stdout + r.stderr, r.stdout
        # PHP 8.0: the php80 mcrypt addon; ionCube has no 8.0 loader and swoole no fixed release
        r, calls = run("CMM_PHP_SLOT=80; unset CMM_PHP_SLOT_EXTS; " + only_new + new_on + "php_slot_extensions", VER="8.0.30", VERNUM="80030")
        assert "rc=0" in r.stdout and "php80-mcrypt.sh" in [c.split()[0] for c in calls], (calls, r.stdout)
        assert "ionCube has no loader for PHP 8.0" in r.stdout and "swoole is not built for PHP 8.0" in r.stdout, r.stdout
        assert "ioncube.sh" not in [c.split()[0] for c in calls] and "swoole" not in [c.split()[0] for c in calls], calls
        # PHP 8.3: swoole builds
        r, calls = run("CMM_PHP_SLOT=83; php_slot_extensions", CMM_PHP_SLOT_EXTS="swoole", VER="8.3.10", VERNUM="80310")
        assert "rc=0" in r.stdout and [c.split()[0] for c in calls] == ["swoole"], (calls, r.stdout)
        # PHP 8.6: no swoole, mcrypt or ionCube yet; best effort (a new slot: no inis yet) says so,
        # the slot's own list refuses
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        r, calls = run("CMM_PHP_SLOT=86; unset CMM_PHP_SLOT_EXTS; " + only_new + new_on + "php_slot_extensions", VER="8.6.0", VERNUM="80600")
        assert "rc=0" in r.stdout and [c.split()[0] for c in calls] == ["mongodb", "zopfli", "brotli", "lz4", "lzf", "zstd"], (calls, r.stdout)
        for msg in ("swoole is not built for PHP 8.6 (no upstream support yet)", "mcrypt is not built for PHP 8.6 (no upstream support yet)",
                    "ionCube has no loader for PHP 8.6 yet"):
            assert msg in r.stdout, (msg, r.stdout)
        for name in ("mcrypt", "swoole", "ioncube"):
            r, calls = run("CMM_PHP_SLOT=86; php_slot_extensions", CMM_PHP_SLOT_EXTS="mongodb " + name, VER="8.6.0", VERNUM="80600")
            assert "rc=1" in r.stdout and calls == [], (name, calls, r.stdout)
        for f in scan.glob("*.ini"):
            if f.name != "zendopcache.ini":
                f.unlink()
        # removing the ionCube loader: it goes from both php -m lists (PHP and Zend modules); every
        # other module must still load
        (scan / "ioncube.ini").write_text("zend_extension=ioncube.so\n")
        (extdir / "ioncube.so").write_text("x")
        r, calls = run("php_slot_ext_remove_files ioncube", CMM_PHP_SLOT_EXTS="igbinary", MODS="igbinary the_ionCube_PHP_Loader",
                       BADLOAD="ionCube Loader", NEEDSO="the_ionCube_PHP_Loader:ioncube")
        assert "rc=0" in r.stdout and "removed ioncube" in r.stdout and not (extdir / "ioncube.so").exists(), (r.stdout, r.stderr)
        assert "ioncube.ini" not in inis(), inis()
        # ...but another module that goes with it still stops the removal
        (scan / "ioncube.ini").write_text("zend_extension=ioncube.so\n")
        (extdir / "ioncube.so").write_text("x")
        r, calls = run("php_slot_ext_remove_files ioncube", CMM_PHP_SLOT_EXTS="", MODS="igbinary", BADLOAD="ionCube Loader", NEEDSO="igbinary:ioncube")
        assert "rc=1" in r.stdout and "igbinary no longer loads without ioncube" in r.stdout + r.stderr, r.stdout
        # ...including one whose name merely contains "ionCube": only the loader's own names are exempt
        (scan / "ioncube.ini").write_text("zend_extension=ioncube.so\n")
        (extdir / "ioncube.so").write_text("x")
        r, calls = run("php_slot_ext_remove_files ioncube", CMM_PHP_SLOT_EXTS="", MODS="Acme_ionCube_integration the_ionCube_PHP_Loader",
                       BADLOAD="ionCube Loader", NEEDSO="Acme_ionCube_integration:ioncube the_ionCube_PHP_Loader:ioncube")
        assert "rc=1" in r.stdout and "Acme ionCube integration no longer loads without ioncube" in r.stdout + r.stderr, r.stdout
        for other in ("the_ionCube_PHP_Loader_diagnostics", "ioncube"):
            (scan / "ioncube.ini").write_text("zend_extension=ioncube.so\n")
            (extdir / "ioncube.so").write_text("x")
            r, calls = run("php_slot_ext_remove_files ioncube", CMM_PHP_SLOT_EXTS="", MODS=other, BADLOAD="ionCube Loader", NEEDSO=other + ":ioncube")
            assert "rc=1" in r.stdout and "no longer loads without ioncube" in r.stdout + r.stderr, (other, r.stdout)
        # ...a name with "+" or "(...)" is still a module; only the loader's own Zend line is exempt
        for other, gone in (("Acme+ionCube", False), ("the_ionCube_PHP_Loader_+_ionCube24", True), ("the_ionCube_PHP_Loader_(enabled)", True)):
            (scan / "ioncube.ini").write_text("zend_extension=ioncube.so\n")
            (extdir / "ioncube.so").write_text("x")
            r, calls = run("php_slot_ext_remove_files ioncube", CMM_PHP_SLOT_EXTS="", MODS=other, BADLOAD="ionCube Loader", NEEDSO=other + ":ioncube")
            assert ("removed ioncube" in r.stdout) == gone and ("rc=0" in r.stdout) == gone, (other, r.stdout, r.stderr)
        if (scan / "ioncube.ini").exists():
            (scan / "ioncube.ini").unlink()
        for f in extdir.glob("*.so"):
            f.unlink()
        # a slot registered before phpslot built extensions, upgraded from the settings: an ini it
        # already has for an extension with no release for its PHP (swoole on 7.4) is never deleted;
        # the build stops so the administrator decides
        Path(tmp, "74.conf").write_text("SLOT=74\n")
        (scan / "swoole.ini").write_text("extension=swoole.so\n")
        (extdir / "swoole.so").write_text("hand-built")
        r, calls = run(f"slot_reg={tmp}/74.conf; " + only_new + "php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles swoole")
        assert "rc=1" in r.stdout and f"but {scan}/swoole.ini is there: take it out with: centmin-cli.sh phpslot ext 74 remove swoole" in r.stdout + r.stderr, (r.stdout, r.stderr)
        assert (scan / "swoole.ini").exists() and (extdir / "swoole.so").read_text() == "hand-built" and calls == [], calls
        # ...a parked one is named as it is; a recorded one with no ini gets the same command
        (scan / "swoole.ini").rename(scan / "swoole.ini.missing-so")
        r, calls = run(f"slot_reg={tmp}/74.conf; " + only_new + "php_slot_extensions", CMM_PHP_SLOT_EXTS="@toggles swoole")
        assert "rc=1" in r.stdout and f"{scan}/swoole.ini.missing-so is there: take it out with" in r.stdout + r.stderr and calls == [], (r.stdout, r.stderr)
        (scan / "swoole.ini.missing-so").unlink()
        r, calls = run("php_slot_extensions", CMM_PHP_SLOT_EXTS="swoole")
        assert "rc=1" in r.stdout and "PHP 8.1 or newer: take it out with: centmin-cli.sh phpslot ext 74 remove swoole, then run this again" in r.stdout + r.stderr, (r.stdout, r.stderr)
        (extdir / "swoole.so").unlink()
    finally:
        shutil.rmtree(tmp)
    ok("slot PECL extension step: toggles or list, build order, slot PHP version locals, skip, failure, load check, removal")


def check_addons():
    """mcrypt and ionCube run as addon scripts: a slot build passes them its paths."""
    tmp = tempfile.mkdtemp()
    try:
        pfx, scan, svr, pbin = Path(tmp, "php74"), Path(tmp, "php74.d"), Path(tmp, "svr"), Path(tmp, "pathbin")
        for d in (pfx / "bin", scan, svr, pbin):
            d.mkdir(parents=True)
        for d in (pfx / "bin", pbin):
            cfg = d / "php-config"
            cfg.write_text("#!/bin/sh\necho %s\n" % ("7.4.33" if d == pfx / "bin" else "8.5.13"))
            cfg.chmod(0o755)
        # php_slot_addon: the script gets the slot's php-config, prefix, scan dir and build dir
        fake = Path(tmp, "addon.sh")
        fake.write_text("#!/bin/sh\necho \"cfg=$CMM_PHP_CONFIG pfx=$CMM_PHP_PREFIX scan=$CONFIGSCANDIR tmp=${DIR_TMP##*/} slot=$CMM_PHP_SLOT args=$*\"\n")
        fake.chmod(0o755)
        code = (f"export CMM_PHP_SLOT=74; CMM_PHP_CONFIG={pfx}/bin/php-config CMM_PHP_PREFIX={pfx} CONFIGSCANDIR={scan} DIR_TMP={svr}/phpslot74-ext\n"
                f"php_slot_addon {fake} menu; echo rc=$?; php_slot_addon {tmp}/missing.sh; echo rc=$?\n")
        r = slot_shell(code)
        assert f"cfg={pfx}/bin/php-config pfx={pfx} scan={scan} tmp=phpslot74-ext slot=74 args=menu\nrc=0" in r.stdout, (r.stdout, r.stderr)
        assert r.stdout.rstrip().endswith("rc=1") and "missing.sh is missing" in r.stdout, r.stdout
        # each addon's own header: the primary keeps its fixed paths; a slot run keeps the paths it
        # was given, and stops when one is missing
        for rel, show in (("addons/php74-mcrypt.sh", 'echo "scan=$CONFIGSCANDIR tmp=$DIR_TMP ver=$PHPCURRENTVER"'),
                          ("addons/ioncube.sh", 'echo "scan=$IONCUBE_SCANDIR tmp=$IONCUBE_TOPDIR ver=$PHPCURRENTVER"')):
            lines = read(rel).split("\n")
            start = [i for i, l in enumerate(lines) if l.startswith("# a PHP-FPM slot build (centmin-cli.sh phpslot)")]
            end = [i for i, l in enumerate(lines) if l.startswith("PHPCURRENTVER=")]
            assert len(start) == 1 and len(end) == 1 and start[0] < end[0], rel
            head = "\n".join(lines[start[0]:end[0] + 1]) + "\n" + show + "\n"
            path = f"{pbin}:{os.environ['PATH']}"
            r = subprocess.run([BASH], input=head, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               env={**ENV, "PATH": path})
            assert r.returncode == 0 and r.stdout.strip() in ("scan=/etc/centminmod/php.d tmp=/svr-setup ver=8.5",), (rel, r.stdout, r.stderr)
            # a run for the primary PHP ignores a slot's php-config the calling shell exported
            r = subprocess.run([BASH], input=head, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               env={**ENV, "PATH": path, "CMM_PHP_CONFIG": f"{pfx}/bin/php-config", "CMM_PHP_PREFIX": str(pfx)})
            assert r.returncode == 0 and r.stdout.strip() == "scan=/etc/centminmod/php.d tmp=/svr-setup ver=8.5", (rel, r.stdout, r.stderr)
            Path(svr, "phpslot74-ext").mkdir(exist_ok=True)
            slot_env = {**ENV, "PATH": path, "CMM_PHP_SLOT": "74", "CMM_PHP_CONFIG": f"{pfx}/bin/php-config", "CMM_PHP_PREFIX": str(pfx),
                        "CONFIGSCANDIR": str(scan), "DIR_TMP": f"{svr}/phpslot74-ext"}
            r = subprocess.run([BASH], input=head, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=slot_env)
            assert r.returncode == 0 and r.stdout.strip() == f"scan={scan} tmp={svr}/phpslot74-ext ver=7.4", (rel, r.stdout, r.stderr)
            # a missing path, or a scan dir or prefix that is not slot 74's own (the primary's php.d)
            Path(tmp, "php.d").mkdir(exist_ok=True)
            Path(tmp, "local").mkdir(exist_ok=True)
            for key, val in (("CONFIGSCANDIR", Path(tmp, "nope")), ("DIR_TMP", Path(tmp, "nope")), ("CMM_PHP_CONFIG", Path(tmp, "nope")),
                             ("CONFIGSCANDIR", Path(tmp, "php.d")), ("CMM_PHP_PREFIX", Path(tmp, "local")), ("CMM_PHP_PREFIX", ""),
                             ("DIR_TMP", svr), ("CMM_PHP_CONFIG", pbin / "php-config")):
                env = dict(slot_env)
                env[key] = str(val)
                r = subprocess.run([BASH], input=head, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
                assert r.returncode == 1 and "is missing or not the slot's own" in r.stdout and "scan=" not in r.stdout, (rel, key, val, r.stdout)
        # the mcrypt addons end with the installer's own status in a slot run (tee's is always 0),
        # and with 0 for the primary as before
        for v in ("72", "73", "74", "80"):
            lines = read(f"addons/php{v}-mcrypt.sh").split("\n")
            start = [i for i, l in enumerate(lines) if l.startswith("starttime=")]
            assert len(start) == 1, v
            tail = "mcrypt_peclinstall() { echo building; return 42; }\n" + "\n".join(lines[start[0]:]) + "\n"
            for slot, logdir, want in (("74", tmp, 42), ("", tmp, 0), ("74", f"{tmp}/nolog", 42)):
                r = subprocess.run([BASH], input=tail, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   env={**ENV, "CENTMINLOGDIR": logdir, "DT": "t", "CMM_PHP_SLOT": slot})
                assert r.returncode == want and "building" in r.stdout, (v, slot, r.returncode, r.stdout, r.stderr)
            # a primary run whose log cannot be written still exits non-zero, as it did before
            r = subprocess.run([BASH], input=tail, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               env={**ENV, "CENTMINLOGDIR": f"{tmp}/nolog", "DT": "t"})
            assert r.returncode != 0, (v, r.returncode)
        # the four mcrypt addons carry the same slot changes
        base = read("addons/php80-mcrypt.sh")
        for v in ("72", "73", "74"):
            other = read(f"addons/php{v}-mcrypt.sh")
            for marker in ("if [[ -n \"${CMM_PHP_SLOT:-}\" && ! -s \"${PHPEXTDIRD}/mcrypt.so\" ]]; then",
                           "    rm -f \"${PHPEXTDIRD}/mcrypt.so\"\n",
                           "./configure --with-mcrypt --with-php-config=\"${CMM_PHP_CONFIG:-/usr/local/bin/php-config}\"",
                           "  pushd \"$DIR_TMP\" || [[ -z \"${CMM_PHP_SLOT:-}\" ]] || return 1\n",
                           "  make install || [[ -z \"${CMM_PHP_SLOT:-}\" ]] || return 1\n",
                           "\"$DIR_TMP\" != */phpslot\"$CMM_PHP_SLOT\"-ext ]]; then",
                           "|| \"$PHPEXTDIRD\" = *..* ]]; then"):
                assert base.count(marker) == 1 and other.count(marker) == 1, (v, marker)
        # ionCube: a ZTS slot gets the _ts loader; the primary copies the loader it always did
        ion = read("addons/ioncube.sh")
        assert ion.count("ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so") == 7 and "ioncube_loader_lin_${ICPHPVER}.so" not in ion
        assert "IONCUBE_TS=''\n" in ion and "|| IONCUBE_TS=_ts\n" in ion
        assert ion.count('if ! tar tzf "$ioncube_tgz" >/dev/null 2>&1; then') == 1 and ion.index("$ioncube_tgz") < ion.index("# check current PHP version")
        # php_ext_slot_so is inert for the primary and needs the .so in a slot; php_ext_devel_pkg
        # pins a slot's -devel package to the installed library's version-release
        cp = (f"source {ROOT / 'inc/compress_php.inc'}\nphp_extension_dir() {{ echo {tmp}/ext; }}\n"
              # rpm -q --qf FMT --whatprovides CAP: "no package provides CAP" (status 1) when nothing does;
              # HAVE=err is an rpm failure, QF=two several releases, none no output, fail output then a failure
              "rpm() { [ \"$HAVE\" = y ] || { [ \"$HAVE\" = err ] && return 2; echo \"no package provides ${!#}\"; return 1; }; "
              "case \"$QF\" in two) printf '1.0.9-10.el9\\n1.0.9-11.el9\\n' ;; none) ;; fail) echo 1.0.9-10.el9; return 2 ;; *) echo 1.0.9-10.el9 ;; esac; }\n"
              "t() { php_ext_slot_so zstd; echo \"so=$?\"; php_ext_devel_pkg brotli-devel 'libbrotlienc.so.1()(64bit)'; }\n"
              "t; CMM_PHP_SLOT=74 t; HAVE=y t; mkdir -p " + tmp + "/ext && echo x > " + tmp + "/ext/zstd.so; CMM_PHP_SLOT=74 HAVE=y t\n")
        r = shell(cp)
        assert r.stdout.split("\n")[:8] == ["so=0", "brotli-devel", f"PHP slot 74: zstd.so is not in {tmp}/ext", "so=1", "brotli-devel",
                                            "so=0", "brotli-devel", "so=0"] and r.stdout.split("\n")[8] == "brotli-devel-1.0.9-10.el9", r.stdout
        for have, qf in (("y", "two"), ("y", "none"), ("y", "fail"), ("err", "")):
            r = shell(cp.split("\nt; ")[0] + f"\nCMM_PHP_SLOT=74 HAVE={have} QF={qf} php_ext_devel_pkg brotli-devel x; echo rc=$?\n")
            assert r.stdout.strip() == "rc=1" and "cannot tell which brotli-devel matches" in r.stderr, (have, qf, r.stdout, r.stderr)
        # php_mcrypt_libs: a slot adds only libmcrypt-devel at the installed libmcrypt's version
        fn = block("inc/php_upgrade.inc", "php_mcrypt_libs() {", "}").replace("/usr/bin/libmcrypt-config", f"{tmp}/libmcrypt-config")
        code = (f"source {ROOT / 'inc/compress_php.inc'}\ncecho() {{ :; }}\nCENTOS_NINE=9 YUMDNFBIN=dnfstub\n"
                "dnfstub() { echo \"dnf $*\"; }\n"
                "rpm() { [ \"$HAVE\" = y ] || { [ \"$HAVE\" = err ] && return 2; echo \"no package provides ${!#}\"; return 1; }; echo 2.5.8-30.el9; }\n" + fn +
                "php_mcrypt_libs; CMM_PHP_SLOT=74 php_mcrypt_libs; CMM_PHP_SLOT=74 HAVE=y php_mcrypt_libs; HAVE=y php_mcrypt_libs\n"
                "CMM_PHP_SLOT=74 HAVE=err php_mcrypt_libs; echo err-rc=$?\n")
        r = shell(code)
        assert [l for l in r.stdout.split("\n") if l.startswith("dnf ")] == [
            "dnf -y install libmcrypt libmcrypt-devel --enablerepo=epel,epel-testing,remi --skip-broken",
            "dnf -y install libmcrypt libmcrypt-devel --enablerepo=epel,epel-testing,remi --skip-broken",
            "dnf -y install libmcrypt-devel-2.5.8-30.el9 --enablerepo=epel,epel-testing,remi --skip-broken",
            "dnf -y install libmcrypt libmcrypt-devel --enablerepo=epel,epel-testing,remi --skip-broken"], r.stdout
        # an rpm failure is not "not installed": nothing is installed for the slot
        assert "err-rc=1" in r.stdout and "cannot tell which libmcrypt-devel matches" in r.stderr, (r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok("mcrypt and ionCube addons: a slot passes its paths; the primary keeps its own; a missing path stops a slot run")


def check_ext_build():
    tmp = tempfile.mkdtemp()
    try:
        scan, envf, reg = Path(tmp, "php74.d"), Path(tmp, "childenv"), Path(tmp, "74.conf")
        record = f"echo \"$CMM_PHP_SLOT_EXTS|$CMM_PHP_SLOT_EXTONLY\" > {envf}"

        def run(cmd, registry=None, child_extra="", child_rc=0):
            if envf.exists():
                envf.unlink()
            code = build_env(tmp, child_rc, 0, child_extra=record + "\n" + child_extra)
            if registry is not None:
                reg.write_text(registry)
            for f in scan.glob("*.ini"):
                if f.name != "zendopcache.ini":
                    f.unlink()
            r = slot_shell(code + cmd + "; echo rc=$?\n")
            return r, (envf.read_text().strip() if envf.exists() else None)

        # what the child is asked to build: toggles for add and for a slot registered before
        # phpslot built extensions, else the recorded list; ext changes it and builds only that
        # add: copies or a marker with no registry (a remove cut short) are not this slot's
        Path(tmp, "php74.phpslot-prev").mkdir(parents=True)
        Path(tmp, ".74.tx").write_text("SLOT=74\n")
        r, env = run("rm -f $PHP_SLOT_REG_DIR/74.conf; php_slot_build add 7.4.33")
        assert env == "@toggles|n", (env, r.stdout, r.stderr)
        assert not Path(tmp, "php74.phpslot-prev").exists() and not Path(tmp, ".74.tx").exists()
        r, env = run("php_slot_build upgrade 7.4.33")
        assert env == "@toggles|n", env
        r, env = run("php_slot_build upgrade 7.4.33", "SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=igbinary\n")
        assert env == "igbinary|n" and "rc=0" in r.stdout, (env, r.stdout)
        r, env = run("php_slot_build ext 7.4.32 remove redis", "SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=igbinary redis\n")
        assert env == "igbinary|remove redis" and "rc=0" in r.stdout, (env, r.stdout, r.stderr)
        assert "removing redis from slot 74 (PHP 7.4.32); it keeps: igbinary" in r.stdout, r.stdout
        # the registry records the kept list the child checked, not what the scan dir holds
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=igbinary redis\n")
        code = build_env(tmp, 0, 0, activate_body="php_slot_commit \"$2\";")
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=igbinary redis\n")
        r = slot_shell(code + "php_slot_build ext 7.4.32 remove redis; echo rc=$?\n")
        assert "rc=0" in r.stdout and "EXTENSIONS=igbinary\n" in reg.read_text(), (r.stdout, r.stderr, reg.read_text())
        # ext add: refused before any change when the slot has it already
        r, env = run("php_slot_build ext 7.4.32 add redis", "SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=redis\n")
        assert "rc=1" in r.stdout and env is None and "already has redis" in r.stderr, (r.stdout, r.stderr)
        # ext add whose strict child build fails: the slot is put back and the marker removed
        r, env = run("php_slot_build ext 7.4.32 add redis", "SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=\n", child_rc=1)
        assert env == "redis|y" and "rc=1" in r.stdout, (r.stdout, r.stderr)
        assert Path(tmp, "php74", "sbin", "php-fpm").read_text() == "old build\n", "ext add failure did not restore the slot"
        assert "back on its previous PHP 7.4.32 build" in r.stdout and not Path(tmp, ".74.tx").exists(), r.stdout
        # a slot registered before phpslot built extensions upgrades from the toggles plus what it enables
        code = build_env(tmp, 0, 0, child_extra=record)
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\n")
        Path(scan, "redis.ini").write_text("extension=redis.so\n")
        r = slot_shell(code + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert envf.read_text().strip() == "@toggles redis|n" and "rc=0" in r.stdout, (envf.read_text(), r.stdout, r.stderr)
        # copies left with the marker (an unfinished build) are the good build: never dropped, restore
        # printed with the restart; a marker with no SLOT line (incomplete) is not the old registry
        Path(tmp, "php74.phpslot-prev").mkdir()
        Path(tmp, "php74.d.phpslot-prev").mkdir()
        Path(tmp, ".74.tx").write_text("SLOT=74\nVERSION=7.4.31\n")
        r = slot_shell(build_env(tmp, 0, 0) + "php_slot_build ext 7.4.32 add igbinary; echo rc=$?\n")
        assert "rc=1" in r.stdout and f"mv -f {tmp}/.74.tx {tmp}/74.conf" in r.stderr and Path(tmp, "php74.phpslot-prev").is_dir(), (r.stdout, r.stderr)
        assert "systemctl restart php74-fpm" in r.stderr, r.stderr
        # run the printed command (restart failing) twice: the second run keeps the restored slot
        cmd = "\n".join(l for l in r.stderr.split("\n") if l.startswith("  ")).replace("systemctl restart php74-fpm", "false")
        (Path(tmp, "php74.phpslot-prev") / "marker-good").write_text("good\n")
        for _ in range(2):
            subprocess.run([BASH, "-c", cmd])
        assert (Path(tmp, "php74") / "marker-good").exists() and Path(tmp, "74.conf").read_text() == "SLOT=74\nVERSION=7.4.31\n", cmd
        # put the slot back as build_env expects for the checks below
        Path(tmp, "php74.phpslot-prev").mkdir()
        Path(tmp, "php74.d.phpslot-prev").mkdir(exist_ok=True)
        Path(tmp, ".74.tx").write_text("")
        r = slot_shell(build_env(tmp, 0, 0) + "php_slot_build ext 7.4.32 add igbinary; echo rc=$?\n")
        assert "rc=1" in r.stdout and f"rm -f {tmp}/.74.tx" in r.stderr and "mv -f " + f"{tmp}/.74.tx" not in r.stderr, r.stderr
        # phpslot ext points at the restore when the slot php is of another branch, a lone scan dir copy too
        shutil.rmtree(Path(tmp, "php74.phpslot-prev"))
        Path(tmp, ".74.tx").unlink()
        code = build_env(tmp, 0, 0)
        Path(tmp, "php74", "bin", "php").write_text("#!/bin/sh\necho 8.3.10\n")
        r = slot_shell(code + "php_slot_ext 74 add redis; echo rc=$?\n")
        assert "rc=1" in r.stdout and "reports '8.3.10'" in r.stderr and "did not finish: phpslot upgrade 7.4.32" in r.stderr, r.stderr
        shutil.rmtree(Path(tmp, "php74.d.phpslot-prev"))
        # a marker that matches the registry is nothing to restore: no hint
        Path(tmp, ".74.tx").write_text(Path(tmp, "74.conf").read_text())
        r = slot_shell(code + "php_slot_ext 74 add redis; echo rc=$?\n")
        assert "rc=1" in r.stdout and "did not finish" not in r.stderr, r.stderr
        Path(tmp, ".74.tx").write_text("")
        # a marker left with no copies (a restore cut short): one that differs from the registry is the
        # registry the restore did not put back yet, so the build stops and prints how to finish
        Path(tmp, ".74.tx").write_text("SLOT=74\nVERSION=7.4.31\n")
        r = slot_shell(build_env(tmp, 0, 0) + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "rc=1" in r.stdout and "is still there, with no copies" in r.stderr and Path(tmp, ".74.tx").exists(), (r.stdout, r.stderr)
        assert f"mv -f {tmp}/.74.tx {tmp}/74.conf && systemctl restart php74-fpm" in r.stderr and f"rm -f {tmp}/.74.tx" in r.stderr, r.stderr
        # one that matches the registry, or is incomplete, is dropped; a new build's marker is the
        # registry as it was, renamed into place complete
        Path(tmp, ".74.tx").write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\n")
        r = slot_shell(build_env(tmp, 0, 0, child_extra=f"cp {tmp}/.74.tx {tmp}/marker-seen; ls -a {tmp} > {tmp}/ls-seen") + "php_slot_build upgrade 7.4.33; echo rc=$?\n")
        assert "rc=0" in r.stdout and not Path(tmp, ".74.tx").exists(), (r.stdout, r.stderr)
        assert ".74.tx.new" not in Path(tmp, "ls-seen").read_text().split()
        assert Path(tmp, "marker-seen").read_text() == "SLOT=74\nVERSION=7.4.32\nPORT=9074\n", Path(tmp, "marker-seen").read_text()
        r, env = run("php_slot_build ext 7.4.32 add redis", "SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=\n",
                     child_extra=f"touch {scan}/redis.ini")
        assert env == "redis|y" and "rc=0" in r.stdout, (r.stdout, r.stderr)
        # an interrupt while the copies are made drops them: the slot is untouched and nothing is refused later
        cpstub = "cp() { command cp \"$@\"; [[ \"${*: -1}\" != *.tx.new ]] || kill -INT $$; }\n"
        code = build_env(tmp, 0, 0)
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=\n")
        r = slot_shell(code + cpstub + "php_slot_build ext 7.4.32 add redis; echo rc=$?\n")
        left = [n for n in ("php74.phpslot-prev", "php74.d.phpslot-prev", ".74.tx", ".74.tx.new") if Path(tmp, n).exists()]
        assert left == [] and Path(tmp, "php74", "sbin", "php-fpm").read_text() == "old build\n", (left, r.stdout, r.stderr)
        # phpslot ext builds no PHP: no ICU snapshot (no rpm, no yum)
        rpmlog = Path(tmp, "rpm-calls")
        r = slot_shell(code + f"rpm() {{ echo \"$*\" >> {rpmlog}; }}\nphp_slot_build ext 7.4.32 add redis; echo rc=$?\n")
        assert "rc=0" in r.stdout and not rpmlog.exists(), (r.stdout, r.stderr)
        # phpslot ext: show, argument and name checks (the stub php reports 7.4.32 and loads everything)
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=igbinary redis\n")
        code = build_env(tmp, 0, 0)
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=igbinary redis\n")
        r = slot_shell(code + "php_slot_ext 74\n")
        assert "slot 74 (PHP 7.4.32) PECL extensions: igbinary redis" in r.stdout and "  igbinary    loaded" in r.stdout, r.stdout
        r = slot_shell(code + "php_slot_ext 7.4 add bogus; echo rc=$?; php_slot_ext 74 frob redis; echo rc=$?; "
                       "php_slot_ext 74 remove 'igbinary redis'; echo rc=$?; php_slot_ext 74 '' redis; echo rc=$?\n")
        assert r.stdout.count("rc=1") == 4 and "'bogus' is not a PECL extension phpslot can build" in r.stderr, (r.stdout, r.stderr)
        assert "'igbinary redis' is not a PECL extension" in r.stderr and "Usage:" in r.stdout, (r.stdout, r.stderr)
        # ext add: refused before any copy when no release builds on the slot's PHP (swoole needs
        # 8.1+), and when the slot already loads it; ionCube is looked up as "ionCube Loader"
        Path(tmp, "php74", "bin", "php").write_text("#!/bin/sh\ncase \"$*\" in *PHP_VERSION_ID*) echo 70432 ;; "
                                                    "*'-- ionCube Loader') exit 0 ;; *extension_loaded*) exit 3 ;; *) echo 7.4.32 ;; esac\n")
        r = slot_shell(code + "php_slot_ext 74 add swoole; echo rc=$?\n")
        assert "rc=1" in r.stdout and "swoole is not built for PHP 7.4" in r.stderr and not Path(tmp, "php74.phpslot-prev").exists(), (r.stdout, r.stderr)
        # ...also when its ini is already there; with no PHP_VERSION_ID number nothing is refused by the check itself
        Path(tmp, "php74.d", "swoole.ini").write_text("extension=swoole.so\n")
        r = slot_shell(code + "php_slot_ext 74 add swoole; echo rc=$?\n")
        assert "rc=1" in r.stdout and "swoole is not built for PHP 7.4" in r.stderr and not Path(tmp, ".74.tx").exists(), (r.stdout, r.stderr)
        Path(tmp, "php74.d", "swoole.ini").unlink()
        r = slot_shell(code + "php_slot_ext_unsupported swoole '' 7.4; echo rc=$?\n")
        assert r.stdout.strip() == "rc=1", r.stdout
        r = slot_shell(code + "php_slot_ext 74 add ioncube; echo rc=$?\n")
        assert "rc=1" in r.stdout and "slot 74 already loads ioncube from another ini" in r.stderr, (r.stdout, r.stderr)
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=mongodb ioncube\n")
        r = slot_shell(code + "php_slot_ext 74\n")
        assert "  mongodb     NOT LOADED" in r.stdout and "  ioncube     loaded" in r.stdout, r.stdout
        # the buildable list is the one for this slot's PHP: no swoole on 7.4
        assert "phpslot can build for PHP 7.4: igbinary redis memcache memcached imagick mailparse timezonedb mongodb zopfli brotli lz4 lzf zstd mcrypt ioncube\n" in r.stdout, r.stdout
        # a slot registered before phpslot built extensions, with a hand-made ini (or a parked one) of an
        # extension phpslot does not build for its PHP: an ext change stops before any copy and names
        # the file and the command that takes it out; removing that one is allowed
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\n")
        Path(tmp, "php74.d", "redis.ini").write_text("extension=redis.so\n")
        for ini in ("swoole.ini", "swoole.ini.missing-so"):
            Path(tmp, "php74.d", ini).write_text("extension=swoole.so\n")
            for cmd in ("add mongodb", "remove redis"):
                r = slot_shell(code + f"php_slot_ext 74 {cmd}; echo rc=$?\n")
                assert "rc=1" in r.stdout and f"php74.d/{ini} is there: take it out first with: centmin-cli.sh phpslot ext 74 remove swoole" in r.stderr, (cmd, r.stdout, r.stderr)
                assert not Path(tmp, "php74.phpslot-prev").exists() and not Path(tmp, ".74.tx").exists(), cmd
            Path(tmp, "php74.d", ini).unlink()
        # the list view shows a parked ini and says it is parked; removing it records the rest
        Path(tmp, "php74.d", "swoole.ini.missing-so").write_text("extension=swoole.so\n")
        r = slot_shell(code + "php_slot_ext 74\n")
        assert "PECL extensions: redis swoole\n" in r.stdout and "  swoole      NOT LOADED (parked as swoole.ini.missing-so" in r.stdout, r.stdout
        r = slot_shell(build_env(tmp, 0, 0, child_extra=record) + "php_slot_ext 74 remove swoole; echo rc=$?\n")
        assert "rc=0" in r.stdout and envf.read_text().strip() == "redis|remove swoole", (r.stdout, r.stderr)
        assert "removing swoole from slot 74 (PHP 7.4.32); it keeps: redis" in r.stdout, r.stdout
        # with two such extensions (memcache made one here), removing either is still allowed, so
        # one never blocks the other's removal
        Path(tmp, "php74.d", "memcache.ini").write_text("extension=memcache.so\n")
        r = slot_shell(build_env(tmp, 0, 0, child_extra=record) + "PHPMEMCACHE_MAXVERNUM=70000; php_slot_ext 74 remove swoole; echo rc=$?\n")
        assert "rc=0" in r.stdout and envf.read_text().strip() == "redis memcache|remove swoole", (r.stdout, r.stderr)
        Path(tmp, "php74.d", "memcache.ini").unlink()
        # a parked ini of an extension that builds is part of what an ext add records
        Path(tmp, "php74.d", "swoole.ini.missing-so").unlink()
        Path(tmp, "php74.d", "mailparse.ini.missing-so").write_text("extension=mailparse.so\n")
        code = build_env(tmp, 0, 0, child_extra=record)
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\n")
        Path(tmp, "php74", "bin", "php").write_text("#!/bin/sh\ncase \"$*\" in *PHP_VERSION_ID*) echo 70432 ;; "
                                                    "*extension_loaded*) exit 3 ;; *) echo 7.4.32 ;; esac\n")
        r = slot_shell(code + "php_slot_ext 74 add mongodb; echo rc=$?\n")
        assert "rc=0" in r.stdout and envf.read_text().strip() == "redis mailparse mongodb|y", (r.stdout, r.stderr)
        for ini in ("redis.ini", "mailparse.ini.missing-so"):
            Path(tmp, "php74.d", ini).unlink()
        # a slot php that reports its version but not PHP_VERSION_ID: nothing is decided or changed
        Path(tmp, "php74", "bin", "php").write_text("#!/bin/sh\ncase \"$*\" in *PHP_VERSION_ID*) exit 255 ;; *) echo 7.4.32 ;; esac\n")
        for cmd in ("", " remove redis", " add mongodb"):
            r = slot_shell(code + f"php_slot_ext 74{cmd}; echo rc=$?\n")
            assert "rc=1" in r.stdout and "did not report its PHP_VERSION_ID" in r.stderr and "phpslot can build" not in r.stdout, (cmd, r.stdout, r.stderr)
            assert not Path(tmp, "php74.phpslot-prev").exists() and not Path(tmp, ".74.tx").exists(), cmd
        reg.write_text("SLOT=74\nVERSION=7.4.32\nPORT=9074\nEXTENSIONS=mongodb ioncube\n")
        # a slot binary of another branch: refused before admission could pick another slot
        Path(tmp, "php74", "bin", "php").write_text("#!/bin/sh\necho 8.3.10\n")
        r = slot_shell(code + "php_slot_ext 74 remove redis; echo rc=$?\n")
        assert "rc=1" in r.stdout and "reports '8.3.10', not a PHP 7.4 release" in r.stderr, (r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok("phpslot ext: child gets the extension list and EXTONLY; failed ext rolls back; old-slot seed; marker keeps unfinished copies; show and name checks")


def check_force_toggles():
    code = ("CMM_PHP_SLOT=74; STRIPPHP=y; OPCACHEOPT=' --disable-opcache'\n"
            "t() { PHP_EXTRAOPTS=$1; if php_slot_force_toggles >/dev/null 2>&1; then echo ok; else echo refused; fi; }\n")
    cases = ((" --with-xsl", "ok"), (" --with-xsl --without-pear", "ok"), (" --with-xsl --sbindir=/usr/local/sbin", "refused"),
             (" --includedir=/usr/local/include", "refused"), (" --program-suffix=74", "refused"),
             (" --with-config-file-path=/etc", "refused"), (" --with-pear=/usr/local/lib/php", "refused"),
             (" --prefix /usr/local", "refused"), (" --with-curl --enable-intl", "ok"),
             (" --with-layout=GNU", "refused"), (" EXTENSION_DIR=/opt/ext", "refused"), (" --disable-opcache", "refused"),
             (" --disable-opcache-jit", "ok"), (" --enable-opcache=no", "refused"))
    code += "\n".join(f"t '{opt}'" for opt, _ in cases)
    code += "\nt ' --with-xsl'; printf '%s|%s|%s|%s|%s\\n' \"$OPCACHEOPT\" \"$STRIPPHP\" \"$CMM_PHP_SLOT_STRIP\" \"$PHP_PGO_TRAINER\" \"$CONFIGSCANDIR\"\n"
    r = slot_shell(code)
    lines = r.stdout.strip().split("\n")
    assert lines[:-2] == [want for _, want in cases], (lines, r.stderr)
    assert lines[-1] == "|n|y|legacy|/etc/centminmod/php74.d", lines[-1]
    r = slot_shell("CMM_PHP_SLOT=74; PHP_EXTRAOPTS=' --with-xsl'; export EXTENSION_DIR=/x; php_slot_force_toggles; echo rc=$?")
    assert "rc=1" in r.stdout, r.stdout
    r = slot_shell("CMM_PHP_SLOT=74; PHP_EXTRAOPTS=''; export INSTALL_ROOT=/stage MAKEFILES=/m; php_slot_force_toggles; echo \"rc=$? [${INSTALL_ROOT:-}${MAKEFILES:-}]\"")
    assert "rc=0 []" in r.stdout, r.stdout
    # a PATH that custom_config.inc set again must not put the primary's php-config first
    r = slot_shell("CMM_PHP_SLOT=74; CMM_PHP_PREFIX=/usr/local/php74; PHP_EXTRAOPTS=''; PATH=/usr/local/bin:$PATH; "
                   "php_slot_force_toggles; echo \"${PATH%%:/usr/local/bin:*}\"")
    assert r.stdout.strip() == "/usr/local/php74/bin:/usr/local/php74/sbin", r.stdout
    ok("force_toggles: directory and program-name options in PHP_EXTRAOPTS are refused; toggles forced")


def check_env_apply():
    tmp = tempfile.mkdtemp()
    try:
        # the parent's lock descriptor 9 is open on the lock file and lockable (flock stubbed)
        code = ("flock() { return 0; }; readlink() { echo /run/centminmod-phpslot.lock; }\n"
                f"php_slot_paths() {{ slot_xy=$1; slot_prefix={tmp}; slot_scandir={tmp}; slot_conf={tmp}/c; "
                f"slot_ini={tmp}/i; slot_unit=php$1-fpm; }}\n: > {tmp}/c; : > {tmp}/i; CONFIGSCANBASE=/etc/centminmod\n"
                "t() { ( eval \"$1\"; if php_slot_env_apply \"$2\" >/dev/null 2>&1; then echo \"ok $CMM_PHP_INI $CONFIGSCANDIR\"; "
                "else echo refused; fi ); }\n"
                "L='CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74 CMM_PHP_SLOT_LOCK_FD=9'\n"
                "t \"$L\" 7.4.33\n"
                "t \"$L ENABLE_MENU=y\" 7.4.33\n"
                "t \"$L INITIALINSTALL=y\" 7.4.33\n"
                "t \"$L\" 8.0.30\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_LOCK_FD=9' 7.4.33\n"
                "t \"$L CONFIGSCANBASE=/opt/cmm\" 7.4.33\n"
                # another process holds the lock, no descriptor was passed, or it is open on another file
                "t \"$L; flock() { return 1; }\" 7.4.33\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74' 7.4.33\n"
                "t \"$L; readlink() { echo /tmp/other; }\" 7.4.33\n"
                "t \"$L CONFIGSCANBASE=/etc/centminmod/\" 7.4.33\n")
        r = slot_shell(code)
        assert r.stdout.strip().split("\n") == [f"ok {tmp}/i {tmp}"] + ["refused"] * 8 + [f"ok {tmp}/i {tmp}"], (r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok("env_apply: refuses menu runs, installs, version mismatch, unprepared slots, a build without the "
       "parent's lock descriptor and a moved CONFIGSCANBASE")


def check_preinstall():
    probe = subprocess.run(["make", "--eval", "x: ; @echo y", "-f", "/dev/null", "x"], stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, encoding="utf-8")
    if probe.stdout.strip() != "y":
        print("SKIP: pre-install directory check (make has no --eval; GNU make 3.82+ needed)")
        return
    tmp = tempfile.mkdtemp()
    try:
        build = Path(tmp, "php-7.4.33", "fpm-build")
        (build / "sapi" / "cli").mkdir(parents=True)
        php = build / "sapi" / "cli" / "php"
        php.write_text("#!/bin/sh\nprintf '%s' \"$CMM_TEST_REPORT\"\n")
        php.chmod(0o755)
        (build / "config.nice").write_text("'../configure' '--enable-fpm' '--enable-opcache'\n")
        makefile = ("prefix = /usr/local/php74\nexec_prefix = ${prefix}\nbindir = ${exec_prefix}/bin\n"
                    "sbindir = ${exec_prefix}/sbin\nsysconfdir = ${prefix}/etc\nincludedir = ${prefix}/include\n"
                    "libdir = ${exec_prefix}/lib\ndatarootdir = ${prefix}/share\nmandir = ${datarootdir}/man\n"
                    "datadir = ${datarootdir}\nlocalstatedir = ${prefix}/var\n"
                    "EXTENSION_DIR = /usr/local/php74/lib/php/extensions/no-debug-non-zts-20190902\n"
                    "program_prefix =\nprogram_suffix =\n")
        good = "/usr/local/php74|/etc/centminmod/php74.d|/usr/local/php74/lib|7.4.33"
        variants = (
            ("default build", makefile, good, "pass"),
            ("includedir moved", makefile.replace("includedir = ${prefix}/include", "includedir = /usr/local/include"), good, "fail"),
            ("program suffix", makefile.replace("program_suffix =", "program_suffix = 74"), good, "fail"),
            ("scan dir wrong", makefile, good.replace("php74.d", "php.d"), "fail"),
            ("sibling prefix", makefile.replace("bindir = ${exec_prefix}/bin", "bindir = /usr/local/php745/bin"), good, "fail"),
        )
        for name, mk, report, want in variants:
            (build / "Makefile").write_text(mk)
            r = slot_shell(f"DIR_TMP={tmp}; phpver=7.4.33; CMM_PHP_SLOT=74; PHP_CUSTOMSSL=n\n"
                           "if php_slot_preinstall_check; then echo pass; else echo fail; fi\n",
                           CMM_TEST_REPORT=report)
            assert r.stdout.strip().split("\n")[-1] == want, (name, r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok("pre-install check: make-resolved install dirs, renamed binaries and compiled paths")


def check_ports():
    tmp = tempfile.mkdtemp()
    try:
        reg, proc, conf = Path(tmp, "reg"), Path(tmp, "proc"), Path(tmp, "zz-phpslots.conf")
        oldconf = Path(tmp, "99-phpslots.conf")
        reg.mkdir()
        src = read(SLOT_INC).replace("/proc/sys/net/ipv4/ip_local_reserved_ports", str(proc)) \
                            .replace("/etc/sysctl.d/zz-centminmod-phpslots.conf", str(conf)) \
                            .replace("/etc/sysctl.d/99-centminmod-phpslots.conf", str(oldconf))
        Path(tmp, "slot.inc").write_text(src)
        # sysctl stub: -p loads the value from the file, -w sets it; the kernel then joins adjacent ports
        sysctl = (f"sysctl() {{ local v; if [[ \"$2\" = -p ]]; then v=$(sed -n 's/^net.ipv4.ip_local_reserved_ports = //p' \"$3\");"
                  f" else v=${{3#*=}}; fi; printf '%s\\n' \"$v\" | sed 's/9080,9081/9080-9081/' > {proc}; }}\n")
        step = (STUBS + sysctl + f"source {tmp}/slot.inc\nPHP_SLOT_REG_DIR={reg}\n"
                f"php_slot_ports_apply ARG; printf '%s|' \"$(cat {proc})\"; [[ -f {conf} ]] && echo file || echo nofile\n")

        def run(ports, before, arg=""):
            for f in reg.glob("*.conf"):
                f.unlink()
            for p in ports:
                Path(reg, f"{p[2:]}.conf").write_text(f"SLOT={p[2:]}\nPORT={p}\n")
            proc.write_text(before + "\n")
            r = shell(step.replace(" ARG;", f" {arg};"))
            assert r.returncode == 0, r.stderr
            return r.stdout.strip()

        assert run(["9074"], "") == "9000-9005,9074|file"
        assert run(["9074", "9080", "9081"], "9000-9005,9074") == "9000-9005,9074,9080-9081|file"
        assert run(["9074", "9080"], "9000-9005,9074,9080-9081") == "9000-9005,9074,9080|file"
        assert run(["9074", "9080"], "9000-9005,9074,9080,10000-10010") == "9000-9005,9074,9080,10000-10010|file"
        assert run([], "9000-9005,9074,9080,10000-10010") == "9000-9005,10000-10010|nofile"
        # a slot port the admin had reserved before the slot existed stays reserved after remove
        assert run(["9074"], "9000-9005,9074") == "9000-9005,9074|file"
        assert "# phpslot ports: \n" in conf.read_text(), conf.read_text()
        assert run([], "9000-9005,9074") == "9000-9005,9074|nofile"
        # a new slot's port is reserved before its registry entry exists (before the first start)
        assert run([], "9000-9005", "9086") == "9000-9005,9086|file"
        assert "# phpslot ports: 9086\n" in conf.read_text(), conf.read_text()
        # the kernel joined slot 80's port to an admin range (9080-9200): removing the slot
        # releases 9080 and keeps the admin's 9081-9200
        conf.write_text("# phpslot ports: 9080\n")
        got = run([], "9000-9005,9080-9200")
        assert got == "9000-9005," + ",".join(str(n) for n in range(9081, 9100)) + ",9100-9200|nofile", got
        # the file phpslot wrote under its old name: its port list carries over and the old file goes
        if conf.exists():
            conf.unlink()
        oldconf.write_text("# phpslot ports: 9080\nnet.ipv4.ip_local_reserved_ports = 9000-9005,9080\n")
        assert run([], "9000-9005,9080") == "9000-9005|nofile" and not oldconf.exists()
        # an admin range covering the slot port before the slot existed: the port is not phpslot's
        assert run(["9080"], "9000-9005,9050-9150").startswith("9000-9005,9050,")
        assert "# phpslot ports: \n" in conf.read_text(), conf.read_text()
        # a read-only /proc/sys (LXC, Docker, nspawn): nothing to do (root can write it anyway)
        if os.geteuid() != 0:
            proc.write_text("9000-9005\n")
            proc.chmod(0o444)
            r = shell(step.replace(" ARG;", " 9086;"))
            assert r.returncode == 0 and r.stdout.startswith("9000-9005|"), (r.stdout, r.stderr)
            proc.chmod(0o644)
        # no ip_local_reserved_ports (OpenVZ, some containers): nothing to do
        proc.unlink()
        r = shell(step.replace(" ARG;", ";").replace(f"printf '%s|' \"$(cat {proc})\"; ", ""))
        assert r.returncode == 0, r.stderr
    finally:
        shutil.rmtree(tmp)
    ok("ports: slot ports are reserved before the first start and released one by one; admin ranges stay")


def check_openssl_recover():
    rec = block("inc/php_configure.inc", "php_customssl_openssl_recover() {", "}")
    tmp = tempfile.mkdtemp()
    try:
        o = Path(tmp, "openssl")
        prelude = f"OPENSSL_CUSTOMPATH={o}\n" + rec
        def tree(path, good=True):
            (path / "bin").mkdir(parents=True)
            (path / "lib").mkdir()
            (path / "bin" / "openssl").write_text("#!/bin/sh\n")
            (path / "bin" / "openssl").chmod(0o755)
            if good:
                (path / "lib" / "libssl.so.1.1").write_text("good")
        ours = "php_customssl_openssl_prev_ours=y\n"
        # 1. a rebuild that exited part way: the snapshot comes back from the EXIT trap path
        tree(Path(tmp, "openssl.prev"))
        o.mkdir()
        r = shell(prelude + ours + "( trap php_customssl_openssl_recover EXIT; exit 1 ); echo rc=$?\n")
        assert (o / "lib" / "libssl.so.1.1").read_text() == "good" and not Path(tmp, "openssl.prev").exists(), r.stdout
        assert "restored the previous build" in r.stdout, r.stdout
        # 2. a good rebuild: the snapshot is dropped
        shutil.copytree(o, Path(tmp, "openssl.prev"))
        r = shell(prelude + ours + "php_customssl_openssl_recover; echo rc=$?\n")
        assert "rc=0" in r.stdout and not Path(tmp, "openssl.prev").exists(), r.stdout
        # 3. no snapshot: nothing to do
        r = shell(prelude + ours + "php_customssl_openssl_recover; echo rc=$?\n")
        assert "rc=0" in r.stdout, r.stdout
        # 3b. a .prev this build did not take is neither restored nor deleted
        tree(Path(tmp, "openssl.prev"), good=False)
        shutil.rmtree(o / "lib")
        r = shell(prelude + "php_customssl_openssl_recover; echo rc=$?\n")
        assert "rc=0" in r.stdout and Path(tmp, "openssl.prev").is_dir() and not (o / "lib").exists(), r.stdout
        shutil.rmtree(Path(tmp, "openssl.prev"))
        (o / "lib").mkdir()
        (o / "lib" / "libssl.so.1.1").write_text("good")
        # 3c. an interrupted rebuild with files in place: the snapshot wins
        shutil.copytree(o, Path(tmp, "openssl.prev"))
        (Path(tmp, "openssl.prev") / "lib" / "libssl.so.1.1").write_text("snapshot")
        r = shell(prelude + ours + "php_customssl_openssl_building=y\n"
                  "( trap '' PIPE; php_customssl_openssl_recover ) | true; echo done\n")
        assert (o / "lib" / "libssl.so.1.1").read_text() == "snapshot" and not Path(tmp, "openssl.prev").exists(), r.stdout
        (o / "lib" / "libssl.so.1.1").write_text("good")
        # 4. ensure takes the snapshot before installopenssl and restores after a failed rebuild
        ens = block("inc/php_configure.inc", "php_customssl_openssl_ensure() {", "}")
        r = shell(prelude + ens + "PHP_CUSTOMSSL=y PHP_CUSTOMSSL_FORCE=n CENTOS_NINE=9 PHPVER_ID=70433 OPENSSL_VERSION=1.1.1w\n"
                  "LIBRESSL_SWITCH=n BORINGSSL_SWITCH=n DIR_TMP=" + tmp + " OPENSSL_LINKFILE=x\n"
                  "openssl_alma_patches_pending() { return 0; }\n: > " + tmp + "/x\n"
                  f"installopenssl() {{ rm -rf {o}; mkdir -p {o}/bin; }}\n"
                  "php_customssl_openssl_ensure; echo rc=$?\n")
        assert "rc=1" in r.stdout and (o / "lib" / "libssl.so.1.1").read_text() == "good", (r.stdout, r.stderr)
        # 5. a build killed mid-rebuild left a partial OpenSSL and the snapshot: the next build puts
        # the snapshot back before deciding anything
        shutil.copytree(o, Path(tmp, "openssl.prev"))
        (o / "lib" / "libssl.so.1.1").unlink()
        r = shell(prelude + ens + "PHP_CUSTOMSSL=y PHP_CUSTOMSSL_FORCE=n CENTOS_NINE=9 PHPVER_ID=70433 OPENSSL_VERSION=1.1.1w\n"
                  "LIBRESSL_SWITCH=n BORINGSSL_SWITCH=n\nopenssl_alma_patches_pending() { return 1; }\n"
                  "php_customssl_openssl_ensure; echo rc=$?\n")
        assert "rc=0" in r.stdout and (o / "lib" / "libssl.so.1.1").read_text() == "good" and not Path(tmp, "openssl.prev").exists(), r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("OpenSSL snapshot: a failed or interrupted /opt/openssl rebuild restores the previous build")


def check_versionlock_targets():
    fn = block("tools/php-libs-versionlock.sh", "php_targets() {", "}")
    tmp = tempfile.mkdtemp()
    try:
        reg = Path(tmp, "reg")
        reg.mkdir()
        Path(reg, "74.conf").write_text("SLOT=74\nPORT=9074\n")
        Path(reg, "x.conf").write_text("SLOT=../../etc\n")
        prefix = Path(tmp, "php74")
        ext = prefix / "lib" / "ext"
        ext.mkdir(parents=True)
        for f in ("opcache.so", "imagick.so"):
            (ext / f).write_text("")
        for b in ("sbin/php-fpm", "bin/php", "bin/php-config"):
            p = prefix / b
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(f"#!/bin/sh\necho {ext}\n")
            p.chmod(0o755)
        # hide the host's primary PHP, so only the slot targets are listed
        fn = fn.replace("/etc/centminmod/php-slots", str(reg)).replace("/usr/local/php$xy", f"{tmp}/php$xy") \
               .replace("/usr/local/bin/php-config", f"{tmp}/no-primary/php-config")
        r = shell("PHP_BINARIES=''; SKIP_EXTENSIONS='imagick.so'\n" + fn + "php_targets\n")
        assert r.returncode == 0, r.stderr
        assert r.stdout.split() == [f"{prefix}/sbin/php-fpm", f"{prefix}/bin/php", f"{ext}/opcache.so"], r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("versionlock: registered slot binaries and extensions join the lock targets")


def nginx_fixture(tmp):
    """Stock php.conf, php-wpsc.conf and php-rediscache.conf plus a WordPress vhost."""
    ngx = Path(tmp, "nginx")
    (ngx / "conf.d").mkdir(parents=True)
    stock = read("config/nginx/php.conf")
    (ngx / "php.conf").write_text(stock)
    (ngx / "php-wpsc.conf").write_text(stock.replace("fastcgi_param  SERVER_NAME        $server_name;",
                                                     "fastcgi_param  SERVER_NAME        $http_host;"))
    (ngx / "php-rediscache.conf").write_text("location ~ \\.php$ {\n    fastcgi_pass   127.0.0.1:9000;\n}\n")
    vhost = ("server {\n  include /usr/local/nginx/conf/php.conf;\n"
             "    include  /usr/local/nginx/conf/php-wpsc.conf ;\n"
             "\t#include /usr/local/nginx/conf/php-rediscache.conf;\n"
             "  include /usr/local/nginx/conf/php-pool2.conf;\n  include /usr/local/nginx/conf/phpstatus.conf;\n"
             "  include /usr/local/nginx/conf/php-rediscache-shortttl.conf;\n"
             "  include /usr/local/nginx/conf/php74-remi.conf;\n}\n")
    (ngx / "conf.d" / "example.test.conf").write_text(vhost)
    (ngx / "conf.d" / "example.test.ssl.conf").write_text(vhost.replace("server {", "server { # ssl"))
    wpinc = ngx / "wpincludes" / "example.test"
    wpinc.mkdir(parents=True)
    (wpinc / "wpsecure_example.test.conf").write_text("location ~ admin-ajax.php { include /usr/local/nginx/conf/php.conf; }\n")
    (wpinc / "php-fastcgicache.conf").write_text("location ~ \\.php$ {\n    fastcgi_pass    wpfcgi_cache_php;\n"
                                                  "    #fastcgi_pass   127.0.0.1:9000;\n}\n")
    tools = Path(tmp, "tools")
    tools.mkdir()
    (tools / "wp_updater_example.test.sh").write_text(
        "#!/bin/bash\nPATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/root/bin:/bin\n"
        "    if [ -x /etc/init.d/php-fpm ]; then\n        /etc/init.d/php-fpm reload\n      else\n"
        "        systemctl reload php-fpm\n      fi\n")
    reg = Path(tmp, "reg")
    reg.mkdir()
    for xy, ver in (("74", "7.4.33"), ("80", "8.0.30"), ("72", "7.2.34")):
        (reg / f"{xy}.conf").write_text(f"SLOT={xy}\nVERSION={ver}\nPORT=90{xy}\n")
    return ngx, tools, reg


def slot_env(tmp, ngx, tools, reg, nginx_ok=True):
    return (f"PHP_SLOT_NGINX={ngx}; PHP_SLOT_WPTOOLS={tools}; PHP_SLOT_REG_DIR={reg}; CENTMINLOGDIR={tmp}/logs\n"
            "systemctl() { return 0; }; cmservice() { :; }\n"
            f"nginx() {{ return {0 if nginx_ok else 1}; }}\n")


def check_clone_sync():
    tmp = tempfile.mkdtemp()
    try:
        ngx, tools, reg = nginx_fixture(tmp)
        r = slot_shell(slot_env(tmp, ngx, tools, reg) + "php_slot_nginx_sync; echo rc=$?\n")
        assert "rc=0" in r.stdout, (r.stdout, r.stderr)
        for xy in ("74", "80", "72"):
            for base in ("php", "php-wpsc", "php-rediscache"):
                clone = (ngx / f"{base.replace('php', 'php' + xy, 1)}.conf").read_text()
                assert clone.startswith("# generated by centmin-cli.sh phpslot from"), base
                src = (ngx / f"{base}.conf").read_text()
                passes = [l for l in clone.split("\n") if l.strip().startswith("fastcgi_pass")]
                assert len(passes) == 1 and passes[0].strip().split()[1] == f"127.0.0.1:90{xy};", passes
                # only the active fastcgi_pass changes; commented alternatives stay as they are
                assert clone.split("\n", 1)[1] == re.sub(r"(?m)^(\s*fastcgi_pass\s+)(dft_php|127\.0\.0\.1:9000)(\s*;)",
                                                         rf"\g<1>127.0.0.1:90{xy}\g<3>", src)
        before = (ngx / "php74.conf").stat().st_mtime_ns
        slot_shell(slot_env(tmp, ngx, tools, reg) + "php_slot_nginx_sync\n")
        assert (ngx / "php74.conf").stat().st_mtime_ns == before, "unchanged clone rewritten"
        (ngx / "php.conf").write_text(read("config/nginx/php.conf").replace(
            "fastcgi_index  index.php;", "fastcgi_index  index.php;\n    fastcgi_pass 127.0.0.1:9001;"))
        r = slot_shell(slot_env(tmp, ngx, tools, reg) + "php_slot_nginx_sync; echo rc=$?\n")
        assert "rc=1" in r.stdout and "customised fastcgi_pass" in r.stdout + r.stderr, r.stdout
        # a second fastcgi_pass inline in a location block counts too
        (ngx / "php.conf").write_text(read("config/nginx/php.conf").replace(
            "fastcgi_index  index.php;", "fastcgi_index  index.php; location /x { fastcgi_pass 127.0.0.1:9001; }"))
        r = slot_shell(slot_env(tmp, ngx, tools, reg) + "php_slot_nginx_sync; echo rc=$?\n")
        assert "rc=1" in r.stdout and "customised fastcgi_pass" in r.stdout + r.stderr, r.stdout
        # slots without the primary php.conf: sync reports it instead of succeeding
        (ngx / "php.conf").rename(ngx / "php.conf.away")
        r = slot_shell(slot_env(tmp, ngx, tools, reg) + "php_slot_nginx_sync; echo rc=$?\n")
        assert "rc=1" in r.stdout and "php.conf is missing" in r.stderr, (r.stdout, r.stderr)
        (ngx / "php.conf.away").rename(ngx / "php.conf")
        # a hand-made php74.conf is reported and kept; the other slots are still regenerated
        (ngx / "php.conf").write_text(read("config/nginx/php.conf"))
        (ngx / "php74.conf").write_text("# my own php74.conf\n")
        (ngx / "php80.conf").unlink()
        r = slot_shell(slot_env(tmp, ngx, tools, reg) + "php_slot_nginx_sync; echo rc=$?\n")
        assert "rc=1" in r.stdout and "was not made by phpslot" in r.stdout + r.stderr, (r.stdout, r.stderr)
        assert (ngx / "php74.conf").read_text() == "# my own php74.conf\n", "hand-made clone overwritten"
        assert (ngx / "php80.conf").read_text().startswith("# generated by centmin-cli.sh phpslot"), "later slot skipped"
    finally:
        shutil.rmtree(tmp)
    ok("sync: clones change only fastcgi_pass; a customised php.conf or a hand-made clone is reported, other slots still sync")


def check_switch():
    if not GNU_SED:
        print("SKIP: " + "switch" + " (needs GNU sed; install gsed or run on an EL host)")
        return
    tmp = tempfile.mkdtemp()
    try:
        ngx, tools, reg = nginx_fixture(tmp)
        files = [ngx / "conf.d" / "example.test.conf", ngx / "conf.d" / "example.test.ssl.conf",
                 ngx / "wpincludes" / "example.test" / "wpsecure_example.test.conf",
                 ngx / "wpincludes" / "example.test" / "php-fastcgicache.conf", tools / "wp_updater_example.test.sh"]
        original = {f: f.read_text() for f in files}
        env = slot_env(tmp, ngx, tools, reg)
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout, (r.stdout, r.stderr)
        v = files[0].read_text()
        for want in ("  include /usr/local/nginx/conf/php74.conf;", "    include  /usr/local/nginx/conf/php74-wpsc.conf ;",
                     "\t#include /usr/local/nginx/conf/php74-rediscache.conf;", "  include /usr/local/nginx/conf/php-pool2.conf;",
                     "  include /usr/local/nginx/conf/phpstatus.conf;", "include /usr/local/nginx/conf/php-rediscache-shortttl.conf;",
                     "include /usr/local/nginx/conf/php74-remi.conf;"):
            assert want in v, want
        assert "php74.conf" in files[2].read_text()
        fc = files[3].read_text()
        assert "    fastcgi_pass    127.0.0.1:9074;" in fc and "    #fastcgi_pass   127.0.0.1:9000;" in fc, fc
        wpu = files[4].read_text()
        assert "PATH=/usr/local/php74/bin:/usr/local/sbin:" in wpu and "        systemctl reload php74-fpm\n" in wpu, wpu
        r = slot_shell(env + "php_slot_vhost_switch example.test 80 --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "php80-wpsc.conf" in files[0].read_text(), r.stdout
        assert "127.0.0.1:9080;" in files[3].read_text() and "PATH=/usr/local/php80/bin:/usr/local/sbin:" in files[4].read_text()
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout, (r.stdout, r.stderr)
        for f in files:
            assert f.read_text() == original[f], f"{f.name} not restored byte for byte"
        assert not Path(tmp, "logs", "phpslot", "example.test.fcgi-orig").exists()
        # nginx -t failure: every file comes back from the backup, the stored line goes away
        r = slot_shell(slot_env(tmp, ngx, tools, reg, nginx_ok=False) +
                       "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        assert "rc=1" in r.stdout, r.stdout
        for f in files:
            assert f.read_text() == original[f], f"{f.name} changed after a failed nginx -t"
        assert not Path(tmp, "logs", "phpslot", "example.test.fcgi-orig").exists()
        r = slot_shell(env + "php_slot_vhost_switch example.test 99; echo rc=$?\n"
                       "php_slot_vhost_switch '../x' 74; echo rc=$?\n")
        assert r.stdout.count("rc=1") == 2, r.stdout
        orig = Path(tmp, "logs", "phpslot", "example.test.fcgi-orig")
        # a failed switch back keeps the stored fastcgi_pass line, so the retry restores it
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and orig.is_file(), r.stdout
        r = slot_shell(slot_env(tmp, ngx, tools, reg, nginx_ok=False) +
                       "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=1" in r.stdout and orig.is_file(), "stored fastcgi_pass line lost after a failed switch back"
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and not orig.exists(), r.stdout
        for f in files:
            assert f.read_text() == original[f], f"{f.name} not restored after a retried switch back"
        # without the stored line, switching back restores the stock wpfcgi_cache_php upstream
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        orig.unlink()
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "stock wpfcgi_cache_php" in r.stdout, r.stdout
        assert files[3].read_text() == original[files[3]], files[3].read_text()
        # an HTTPS-default vhost has only domain.ssl.conf
        files[0].unlink()
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "php74.conf;" in files[1].read_text(), (r.stdout, r.stderr)
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and files[1].read_text() == original[files[1]], r.stdout
        # 7.4 means slot 74, as for remove
        r = slot_shell(env + "php_slot_vhost_switch example.test 7.4 --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "php74.conf;" in files[1].read_text(), (r.stdout, r.stderr)
        # the stored line lost while on slot 74: moving on to slot 80 stores the stock upstream, never 9074
        orig.unlink()
        r = slot_shell(env + "php_slot_vhost_switch example.test 80 --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "wpfcgi_cache_php" in orig.read_text() and "9074" not in orig.read_text(), orig.read_text()
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and files[3].read_text() == original[files[3]], files[3].read_text()
        # an unusable stored line (an empty file after a full disk) gives the stock upstream
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        orig.write_text("")
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "not usable" in r.stdout and files[3].read_text() == original[files[3]], r.stdout
        # a failed nginx reload puts the files back, so they match what nginx still runs
        r = slot_shell(env + "cmservice() { return 1; }\nphp_slot_vhost_switch example.test 74; echo rc=$?\n")
        assert "rc=1" in r.stdout and "did not reload" in r.stderr, (r.stdout, r.stderr)
        for f in files[1:]:
            assert f.read_text() == original[f], f"{f.name} changed after a failed reload"
        assert not orig.exists(), "stored line kept after a switch that did not happen"
        fcf = files[3]
        # a hand-made backend line with a trailing comment comes back as it was
        fcf.write_text(original[fcf].replace("    fastcgi_pass    wpfcgi_cache_php;", "    fastcgi_pass admin_pool; # keep"))
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and "    fastcgi_pass admin_pool; # keep" in fcf.read_text(), (r.stdout, fcf.read_text())
        # a saved line left from earlier is replaced by the line the site uses now
        fcf.write_text(original[fcf])
        orig.write_text("    fastcgi_pass old_pool;\n")
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and fcf.read_text() == original[fcf], fcf.read_text()
        # a quoted slot endpoint is a slot, never saved as the primary line
        fcf.write_text(original[fcf].replace("wpfcgi_cache_php;", '"127.0.0.1:9074";'))
        r = slot_shell(env + "php_slot_vhost_switch example.test 80 --no-reload; php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and fcf.read_text() == original[fcf], fcf.read_text()
        # an inline second fastcgi_pass in the cache include stops the switch
        fcf.write_text(original[fcf] + "location /x { fastcgi_pass 127.0.0.1:9000; }\n")
        r = slot_shell(env + "php_slot_vhost_switch example.test 74 --no-reload; echo rc=$?\n")
        assert "rc=1" in r.stdout and "exactly one active fastcgi_pass" in r.stderr, (r.stdout, r.stderr)
        fcf.write_text(original[fcf])
        # nginx stopped: the files change, no reload is attempted
        r = slot_shell(env + "systemctl() { [[ \"$*\" = 'is-active --quiet nginx' ]] && return 3; return 0; }\n"
                       "cmservice() { echo reload-attempted >&2; return 1; }\n"
                       "php_slot_vhost_switch example.test 74; echo rc=$?\n")
        assert "rc=0" in r.stdout and "nginx is not running" in r.stdout and "reload-attempted" not in r.stderr, (r.stdout, r.stderr)
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and fcf.read_text() == original[fcf], r.stdout
        # nginx still activating: it may have read the old vhost, so the reload is tried;
        # the stub reload fails, so the switch is undone
        r = slot_shell(env + "systemctl() { [[ \"$*\" = 'is-active --quiet nginx' ]] && return 3;"
                       " [[ \"$*\" = 'show -p ActiveState --value nginx' ]] && echo activating; return 0; }\n"
                       "cmservice() { echo reload-attempted >&2; return 1; }\n"
                       "php_slot_vhost_switch example.test 74; echo rc=$?\n")
        assert "rc=1" in r.stdout and "nginx is not running" not in r.stdout, r.stdout
        assert "reload-attempted" in r.stderr and "nginx did not reload" in r.stderr, r.stderr
        assert fcf.read_text() == original[fcf], fcf.read_text()
        r = slot_shell(env + "php_slot_vhost_switch example.test primary --no-reload; echo rc=$?\n")
        assert "rc=0" in r.stdout and fcf.read_text() == original[fcf], r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("switch: includes, FastCGI pass and wp_updater move and return byte for byte; failed switch back or reload, "
       "lost or unusable stored line, X.Y targets and HTTPS-default vhosts handled")


def check_wp_select():
    tmp = tempfile.mkdtemp()
    try:
        ngx, tools, reg = nginx_fixture(tmp)
        env = slot_env(tmp, ngx, tools, reg)
        empty = Path(tmp, "noreg")
        empty.mkdir()
        r = slot_shell(f"PHP_SLOT_REG_DIR={empty}\nwp_php_select; echo \"rc=$? [${{WP_PHPSLOT_ID:-}}]\"\n")
        assert r.stdout.strip() == "rc=0 []", r.stdout
        r = slot_shell(env + "WP_PHPSLOT=74 wp_php_select >/dev/null; echo \"rc=$? $WP_PHPSLOT_ID $WP_PHP_CONF $WP_PHP_PORT $WP_PHP_CLI\"\n"
                       "bash -c 'echo \"env=$WP_PHP_BACKEND\"'\n")
        lines = r.stdout.strip().split("\n")
        assert lines[0] == "rc=0 74 php74.conf 9074 /usr/local/php74/bin/php", lines
        assert lines[1] == "env=127.0.0.1:9074", lines
        assert (ngx / "php74.conf").exists()
        r = slot_shell(env + "WP_PHPSLOT=7.4 wp_php_select >/dev/null; echo \"rc=$? $WP_PHPSLOT_ID\"\n")
        assert r.stdout.strip() == "rc=0 74", r.stdout
        r = slot_shell(env + "for s in 72 99 'x;y'; do ( WP_PHPSLOT=$s wp_php_select >/dev/null 2>&1; echo rc=$? ); done\n"
                       "WP_PHPSLOT=primary wp_php_select; echo \"rc=$? [${WP_PHPSLOT_ID:-}]\"\n")
        assert r.stdout.strip().split("\n") == ["rc=1", "rc=1", "rc=1", "rc=0 []"], r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("menu 22 selector: silent without slots; WP_PHPSLOT picks a running PHP 7.4+ slot, others are refused")


def check_main():
    code = ("php_slot_build() { echo \"build $*\"; }; php_slot_remove() { echo \"remove $*\"; }\n"
            "php_slot_list() { echo list; }; php_slot_lock() { :; }; php_slot_vhost_switch() { echo \"switch $*\"; }\n"
            "php_slot_nginx_sync() { :; }; php_slot_ext() { echo \"ext $*\"; }\n"
            "t() { local out; if out=$(php_slot_main \"$@\" 2>/dev/null); then echo \"${out%%$'\\n'*}\"; else echo usage; fi; }\n"
            "t add 7.4.33; t add 7.4.33 --force; t add 7.4.33 --dry-run; t upgrade; t list; t list x\n"
            "t remove 74; t remove 74 --dry-run; t switch a.test 74; t switch a.test 74 --no-reload; t sync x; t bogus\n"
            "t ext 74; t ext 74 add redis; t ext 74 add; t ext\n")
    r = slot_shell(code)
    assert r.stdout.strip().split("\n") == ["build add 7.4.33", "build add 7.4.33", "usage", "usage", "list", "usage",
                                            "remove 74", "usage", "switch a.test 74", "usage", "usage", "usage",
                                            "ext 74", "ext 74 add redis", "usage", "usage"], r.stdout
    ok("phpslot arguments: an extra or missing argument (remove 74 --dry-run) stops the command; --force is ignored")


def check_wp_backends():
    if not shutil.which("perl"):
        print("SKIP: WordPress PHP backend check (no perl)")
        return
    # the function ends after its perl heredoc, whose own closing braces sit at column 0
    fn = block("inc/wpsetup.inc", "wp_php_config_backends() {", "WP_PHP_BACKENDS") + "}\n"
    tmp = tempfile.mkdtemp()
    try:
        mixed, slot = Path(tmp, "mixed.conf"), Path(tmp, "slot.conf")
        mixed.write_text("location ~ \\.php$ {\n  fastcgi_pass 127.0.0.1:9074;\n  location /a { fastcgi_pass 127.0.0.1:9000; }\n}\n")
        slot.write_text("location ~ \\.php$ {\n  fastcgi_pass 127.0.0.1:9074;\n}\n")
        r = shell(fn + f"wp_php_config_backends {slot} php; echo rc=$?\nwp_php_config_backends {mixed} php; echo rc=$?\n",
                  WP_PHP_BACKEND="127.0.0.1:9074")
        assert r.stdout.split()[:2] == ["127.0.0.1:9074", "rc=0"] and r.stdout.split()[2] != "rc=0", (r.stdout, r.stderr)
        r = shell(fn + f"wp_php_config_backends {slot} php; echo rc=$?\n")
        assert len(r.stdout.split()) == 1 and r.stdout.split()[0] != "rc=0", r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("menu 22 preflight: a slot site must pass PHP to its slot only, never to the primary as well")


def main():
    check_syntax()
    check_defaults()
    check_guarded_calls()
    check_configure_append()
    check_guard_truth_tables()
    check_enchant_block()
    check_libzip_remove()
    check_lock()
    check_slot_wiring()
    check_render()
    check_admit()
    check_icu_restore()
    check_rollback()
    check_ext_list()
    check_extensions()
    check_imap_primary()
    check_addons()
    check_ext_build()
    check_remove()
    check_force_toggles()
    check_env_apply()
    check_preinstall()
    check_ports()
    check_openssl_recover()
    check_versionlock_targets()
    check_clone_sync()
    check_switch()
    check_wp_select()
    check_main()
    check_wp_backends()
    print(f"{len(PASSED)} PHP slot checks passed")


if __name__ == "__main__":
    main()
