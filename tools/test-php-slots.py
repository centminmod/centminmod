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
    for rel in HOOKED:
        r = subprocess.run([BASH, "-n", str(ROOT / rel)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           encoding="utf-8")
        assert r.returncode == 0, (rel, r.stderr)
    ok("bash -n on every hooked file")


def check_defaults():
    seen = set()
    for rel in HOOKED:
        for m in re.finditer(r"\$\{(CMM_[A-Z_]+):-([^}]*)\}", read(rel)):
            name, default = m.groups()
            if name not in DEFAULTS:
                continue  # build settings such as CMM_PHP_OPT_PAIR_READY, not slot paths
            assert default == DEFAULTS[name], (rel, name, default)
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
                guarded = SLOT in l or lines[i - 1].strip() == f"if [[ -n {SLOT} ]]; then"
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
    assert '[[ "${1:-}" = phpupgrade ]] || unset CMM_PHP_SLOT CMM_PHP_SLOT_PREPARED' in cli
    assert '        phpslot)\n        php_slot_main "${@:2}"\n        exit $?\n' in cli
    ok("php_slot.inc is sourced by centmin.sh and centmin-cli.sh; only phpupgrade keeps CMM_PHP_SLOT")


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
        r = slot_shell(f"php_slot_paths 80; slot_unitfile={tmp}/u.service; systemd-detect-virt() {{ return 1; }}\n"
                       f"php_slot_render_unit 8.0.30 && cat {tmp}/u.service\n")
        assert r.returncode == 0, r.stderr
        unit = r.stdout.split("\n")
        for want in ("Type=forking", "RuntimeDirectory=php80-fpm", "PIDFile=/run/php80-fpm/php-fpm.pid",
                     "ExecStart=/usr/local/php80/sbin/php-fpm --daemonize --fpm-config "
                     "/usr/local/php80/etc/php-fpm.conf --pid /run/php80-fpm/php-fpm.pid",
                     "ExecReload=/bin/kill -USR2 $MAINPID", "KillSignal=SIGQUIT", "Nice=-10",
                     "Restart=on-failure", "WantedBy=multi-user.target"):
            assert want in unit, want
        assert not any("php-fpm.service" in l for l in unit)
        r = slot_shell(f"php_slot_paths 80; slot_logrotate={tmp}/lr; php_slot_render_logrotate && cat {tmp}/lr\n")
        assert "/var/log/php80-fpm/*.log {" in r.stdout and "$(cat /run/php80-fpm/php-fpm.pid" in r.stdout, r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("render: slot php-fpm.conf (both templates), systemd unit and logrotate use only slot paths")


def check_admit():
    tmp = tempfile.mkdtemp()
    try:
        Path(tmp, "81.conf").write_text("SLOT=81\n")
        # slot prefixes and units live under the temp dir, so a real slot on the host cannot change a result
        base = (f"PHP_SLOT_REG_DIR={tmp}; uname() {{ echo x86_64; }}; ss() {{ :; }}; systemctl() {{ :; }}\n"
                "eval \"$(declare -f php_slot_paths | sed '1s/php_slot_paths/php_slot_paths_real/')\"\n"
                f"php_slot_paths() {{ php_slot_paths_real \"$1\" || return 1; slot_prefix={tmp}/php$1; "
                f"slot_unitfile={tmp}/php$1-fpm.service; }}\n"
                "try() { ( unset CENTOS_EIGHT CENTOS_NINE CENTOS_TEN; eval \"$1\"; if php_slot_admit \"$2\" \"$3\" \"$4\" >/dev/null 2>&1;"
                " then echo \"$5 ok\"; else echo \"$5 refused\"; fi ); }\n")
        cases = (
            ("CENTOS_EIGHT=8", "add", "7.2.34", "n", "el8-72", "refused"),
            ("CENTOS_EIGHT=8", "add", "7.2.34", "y", "el8-72-force", "ok"),
            ("CENTOS_EIGHT=8", "add", "7.1.33", "y", "el8-71", "refused"),
            ("CENTOS_NINE=9", "add", "7.3.33", "y", "el9-73", "refused"),
            ("CENTOS_NINE=9", "add", "7.4.33", "n", "el9-74", "ok"),
            ("CENTOS_TEN=10", "add", "7.4.33", "n", "el10-74", "refused"),
            ("CENTOS_TEN=10", "add", "7.4.33", "y", "el10-74-force", "ok"),
            ("CENTOS_TEN=10", "add", "8.0.30", "n", "el10-80", "ok"),
            ("CENTOS_TEN=10", "add", "8.6.0", "n", "el10-86", "ok"),
            ("CENTOS_TEN=10", "add", "7.5.0", "y", "branch-75", "refused"),
            ("CENTOS_TEN=10", "add", "8.5.0RC1", "n", "rc", "refused"),
            ("CENTOS_TEN=10", "add", "8.5", "n", "no-patch", "refused"),
            ("CENTOS_SEVEN=7", "add", "7.4.33", "n", "el7", "refused"),
            ("CENTOS_NINE=9; uname() { echo aarch64; }", "add", "7.4.33", "n", "arm", "refused"),
            ("CENTOS_NINE=9", "add", "8.1.34", "n", "add-existing", "refused"),
            ("CENTOS_NINE=9", "upgrade", "8.1.34", "n", "upgrade-existing", "ok"),
            ("CENTOS_NINE=9", "upgrade", "8.0.30", "n", "upgrade-missing", "refused"),
            ("CENTOS_NINE=9; ss() { echo LISTEN; }", "add", "7.4.33", "n", "port-busy", "refused"),
        )
        code = base + "\n".join(f"try '{s}' {m} {v} {f} {name}" for s, m, v, f, name, _ in cases) + "\n"
        r = slot_shell(code)
        got = dict(l.split() for l in r.stdout.strip().split("\n"))
        for *_, name, want in cases:
            assert got.get(name) == want, (name, got.get(name), r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok(f"admission: {len(cases)} OS/version/registry cases follow the per-OS gate and --force rules")


def check_force_toggles():
    code = ("CMM_PHP_SLOT=74; STRIPPHP=y; OPCACHEOPT=' --disable-opcache'\n"
            "t() { PHP_EXTRAOPTS=$1; if php_slot_force_toggles >/dev/null 2>&1; then echo ok; else echo refused; fi; }\n")
    cases = ((" --with-xsl", "ok"), (" --with-xsl --without-pear", "ok"), (" --with-xsl --sbindir=/usr/local/sbin", "refused"),
             (" --includedir=/usr/local/include", "refused"), (" --program-suffix=74", "refused"),
             (" --with-config-file-path=/etc", "refused"), (" --with-pear=/usr/local/lib/php", "refused"),
             (" --prefix /usr/local", "refused"), (" --with-curl --enable-intl", "ok"))
    code += "\n".join(f"t '{opt}'" for opt, _ in cases)
    code += "\nt ' --with-xsl'; printf '%s|%s|%s|%s|%s\\n' \"$OPCACHEOPT\" \"$STRIPPHP\" \"$CMM_PHP_SLOT_STRIP\" \"$PHP_PGO_TRAINER\" \"$CONFIGSCANDIR\"\n"
    r = slot_shell(code)
    lines = r.stdout.strip().split("\n")
    assert lines[:-2] == [want for _, want in cases], (lines, r.stderr)
    assert lines[-1] == "|n|y|legacy|/etc/centminmod/php74.d", lines[-1]
    r = slot_shell("CMM_PHP_SLOT=74; PHP_EXTRAOPTS=' --with-xsl'; export EXTENSION_DIR=/x; php_slot_force_toggles; echo rc=$?")
    assert "rc=1" in r.stdout, r.stdout
    ok("force_toggles: directory and program-name options in PHP_EXTRAOPTS are refused; toggles forced")


def check_env_apply():
    tmp = tempfile.mkdtemp()
    try:
        code = (f"php_slot_paths() {{ slot_xy=$1; slot_prefix={tmp}; slot_scandir={tmp}; slot_conf={tmp}/c; "
                f"slot_ini={tmp}/i; slot_unit=php$1-fpm; }}\n: > {tmp}/c; : > {tmp}/i; CONFIGSCANBASE=/etc/centminmod\n"
                "t() { ( eval \"$1\"; if php_slot_env_apply \"$2\" >/dev/null 2>&1; then echo \"ok $CMM_PHP_INI $CONFIGSCANDIR\"; "
                "else echo refused; fi ); }\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74' 7.4.33\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74 ENABLE_MENU=y' 7.4.33\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74 INITIALINSTALL=y' 7.4.33\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74' 8.0.30\n"
                "t 'CMM_PHP_SLOT=74' 7.4.33\n"
                "t 'CMM_PHP_SLOT=74 CMM_PHP_SLOT_PREPARED=74 CONFIGSCANBASE=/opt/cmm' 7.4.33\n")
        r = slot_shell(code)
        assert r.stdout.strip().split("\n") == [f"ok {tmp}/i {tmp}"] + ["refused"] * 5, (r.stdout, r.stderr)
    finally:
        shutil.rmtree(tmp)
    ok("env_apply: refuses menu runs, installs, version mismatch, unprepared slots and a moved CONFIGSCANBASE")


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
        reg, proc, conf = Path(tmp, "reg"), Path(tmp, "proc"), Path(tmp, "99-phpslots.conf")
        reg.mkdir()
        src = read(SLOT_INC).replace("/proc/sys/net/ipv4/ip_local_reserved_ports", str(proc)) \
                            .replace("/etc/sysctl.d/99-centminmod-phpslots.conf", str(conf))
        Path(tmp, "slot.inc").write_text(src)
        # sysctl stub: -p loads the value from the file, -w sets it; the kernel then joins adjacent ports
        sysctl = (f"sysctl() {{ local v; if [[ \"$2\" = -p ]]; then v=$(sed -n 's/^net.ipv4.ip_local_reserved_ports = //p' \"$3\");"
                  f" else v=${{3#*=}}; fi; printf '%s\\n' \"$v\" | sed 's/9080,9081/9080-9081/' > {proc}; }}\n")
        step = (STUBS + sysctl + f"source {tmp}/slot.inc\nPHP_SLOT_REG_DIR={reg}\n"
                f"php_slot_ports_apply; printf '%s|' \"$(cat {proc})\"; [[ -f {conf} ]] && echo file || echo nofile\n")

        def run(ports, before):
            for f in reg.glob("*.conf"):
                f.unlink()
            for p in ports:
                Path(reg, f"{p[2:]}.conf").write_text(f"SLOT={p[2:]}\nPORT={p}\n")
            proc.write_text(before + "\n")
            r = shell(step)
            assert r.returncode == 0, r.stderr
            return r.stdout.strip()

        assert run(["9074"], "") == "9000-9005,9074|file"
        assert run(["9074", "9080", "9081"], "9000-9005,9074") == "9000-9005,9074,9080-9081|file"
        assert run(["9074", "9080"], "9000-9005,9074,9080-9081") == "9000-9005,9074,9080|file"
        assert run(["9074", "9080"], "9000-9005,9074,9080,10000-10010") == "9000-9005,9074,9080,10000-10010|file"
        assert run([], "9000-9005,9074,9080,10000-10010") == "9000-9005,10000-10010|nofile"
    finally:
        shutil.rmtree(tmp)
    ok("ports: slot ports are reserved and released one by one; 9000-9005 and foreign ranges stay")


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
        # 1. a rebuild that exited part way: the snapshot comes back from the EXIT trap path
        tree(Path(tmp, "openssl.prev"))
        o.mkdir()
        r = shell(prelude + "( trap php_customssl_openssl_recover EXIT; exit 1 ); echo rc=$?\n")
        assert (o / "lib" / "libssl.so.1.1").read_text() == "good" and not Path(tmp, "openssl.prev").exists(), r.stdout
        assert "restoring the previous build" in r.stdout, r.stdout
        # 2. a good rebuild: the snapshot is dropped
        shutil.copytree(o, Path(tmp, "openssl.prev"))
        r = shell(prelude + "php_customssl_openssl_recover; echo rc=$?\n")
        assert "rc=0" in r.stdout and not Path(tmp, "openssl.prev").exists(), r.stdout
        # 3. no snapshot: nothing to do
        r = shell(prelude + "php_customssl_openssl_recover; echo rc=$?\n")
        assert "rc=0" in r.stdout, r.stdout
        # 4. ensure takes the snapshot before installopenssl and restores after a failed rebuild
        ens = block("inc/php_configure.inc", "php_customssl_openssl_ensure() {", "}")
        r = shell(prelude + ens + "PHP_CUSTOMSSL=y PHP_CUSTOMSSL_FORCE=n CENTOS_NINE=9 PHPVER_ID=70433 OPENSSL_VERSION=1.1.1w\n"
                  "LIBRESSL_SWITCH=n BORINGSSL_SWITCH=n DIR_TMP=" + tmp + " OPENSSL_LINKFILE=x\n"
                  "openssl_alma_patches_pending() { return 0; }\n: > " + tmp + "/x\n"
                  f"installopenssl() {{ rm -rf {o}; mkdir -p {o}/bin; }}\n"
                  "php_customssl_openssl_ensure; echo rc=$?\n")
        assert "rc=1" in r.stdout and (o / "lib" / "libssl.so.1.1").read_text() == "good", (r.stdout, r.stderr)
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
    finally:
        shutil.rmtree(tmp)
    ok("sync: phpXY.conf, phpXY-wpsc.conf and phpXY-rediscache.conf change only fastcgi_pass; a customised php.conf stops")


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
    finally:
        shutil.rmtree(tmp)
    ok("switch: includes, FastCGI cache pass and wp_updater move to a slot and back byte for byte; nginx -t failure restores")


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
        r = slot_shell(env + "for s in 72 99 'x;y'; do ( WP_PHPSLOT=$s wp_php_select >/dev/null 2>&1; echo rc=$? ); done\n"
                       "WP_PHPSLOT=primary wp_php_select; echo \"rc=$? [${WP_PHPSLOT_ID:-}]\"\n")
        assert r.stdout.strip().split("\n") == ["rc=1", "rc=1", "rc=1", "rc=0 []"], r.stdout
    finally:
        shutil.rmtree(tmp)
    ok("menu 22 selector: silent without slots; WP_PHPSLOT picks a running PHP 7.4+ slot, others are refused")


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
    check_force_toggles()
    check_env_apply()
    check_preinstall()
    check_ports()
    check_openssl_recover()
    check_versionlock_targets()
    check_clone_sync()
    check_switch()
    check_wp_select()
    print(f"{len(PASSED)} PHP slot checks passed")


if __name__ == "__main__":
    main()
