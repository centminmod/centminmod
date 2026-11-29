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
                assert guarded, (rel, i + 1, l)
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


def main():
    check_syntax()
    check_defaults()
    check_guarded_calls()
    check_configure_append()
    check_guard_truth_tables()
    check_enchant_block()
    check_libzip_remove()
    check_lock()
    print(f"{len(PASSED)} PHP slot checks passed")


if __name__ == "__main__":
    main()
