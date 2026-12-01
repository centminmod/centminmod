#!/usr/bin/env python3
"""Run the real NGINX_PQ_GROUPS helpers (inc/nginx_configure.inc) and the
restore interlock (tools/nginx-binary-backup.sh) against fixture configs, with
nginx, ldd and update-crypto-policies faked and every path moved into a temp
directory. Needs GNU coreutils (chown/chmod --reference): run it on an EL
host, e.g. python3 tools/test-nginx-pq-groups.py (set TMPDIR to an
exec-capable directory if /tmp is noexec)."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
bash = os.environ.get("BASH_BIN") or shutil.which("bash") or "/bin/bash"
src = (root / "inc/nginx_configure.inc").read_text()
helper = src[src.index("# NGINX_PQ_GROUPS helpers: begin"):src.index("# NGINX_PQ_GROUPS helpers: end")]
backup_tool = (root / "tools/nginx-binary-backup.sh").read_text()
interlock = backup_tool[backup_tool.index("pq_groups_restore_check() {"):backup_tool.index("\nbin_restore() {")]

LINE = ("ssl_ecdh_curve X25519MLKEM768:?SecP256r1MLKEM768:?SecP384r1MLKEM1024/?X25519:?secp256r1:?X448:"
        "?secp521r1:?secp384r1:?ffdhe2048:?ffdhe3072:?ffdhe4096:?ffdhe6144:?ffdhe8192; # centminmod-pq-groups")
EL9_GROUPS = "*X25519:secp256r1:X448:secp521r1:secp384r1:ffdhe2048:ffdhe3072:ffdhe4096:ffdhe6144:ffdhe8192"
OSSL = "OpenSSL 3.5.9 29 Sep 2026"
AWSLC = "OpenSSL 1.1.1 (compatible; AWS-LC 5.15.0) (running with AWS-LC 5.15.0)"

# nginx -t -c FILE: t.conf is the throwaway validation config (it must hold the
# exact line and a TLS server); any other FILE is the candidate nginx.conf.
FAKE_NGINX = r'''#!/bin/bash
echo "nginx $*" >> "$work/calls"
conf="$work/local/nginx/conf/nginx.conf"
c=""; prev=""; for a in "$@"; do [[ "$prev" = -c ]] && c=$a; prev=$a; done
case "$1" in
  -V) printf 'nginx version: nginx/1.31.10\nbuilt with %s\nconfigure arguments: %s\n' "$NGX_SSL" "$NGX_ARGS" >&2; exit 0 ;;
  -T) [[ -z "$NGX_T_FAIL" ]] || { echo "nginx: [emerg] test failed" >&2; exit 1; }
      for f in "$conf" "$work"/local/nginx/conf/conf.d/*.conf; do [[ -f "$f" ]] || continue; printf '# configuration file %s:\n' "$f"; cat "$f"; done ;;
  -t) if [[ "${c##*/}" = t.conf ]]; then
        [[ -z "$NGX_VALIDATE_FAIL" ]] && grep -qxF "  $PQLINE" "$c" && grep -q 'listen 127.0.0.1:[0-9]* ssl; ssl_reject_handshake on;' "$c" && grep -q '^events {}' "$c"
        exit
      fi
      [[ -n "$c" ]] || c=$conf
      if [[ -n "$NGX_T_FAIL_WITH_LINE" ]] && grep -q centminmod-pq-groups "$c"; then echo "nginx: [emerg] rejected" >&2; exit 1; fi ;;
esac
'''
FAKE_LDD = '#!/bin/bash\necho "\tlibssl.so.3 => ${LDD_SSL:-/lib64/libssl.so.3} (0x00007f0000000000)"\n'
FAKE_UCP = '#!/bin/bash\ncase "$1" in --show) [[ -n "$POLICY" ]] && echo "$POLICY" ;; --check) exit "${UCP_CHECK_RC:-0}" ;; esac\n'


def base(anchor="  include /usr/local/nginx/conf/ssl_include.conf;", body=""):
    return f"user nginx;\nevents {{}}\nhttp {{\n{anchor}\n{body}  server {{ listen 80; }}\n}}\n"


def added(text, indent="  "):
    anchor = "include /usr/local/nginx/conf/ssl_include.conf;"
    out = []
    for line in text.splitlines(keepends=True):
        out.append(line)
        if line.strip().split("#")[0].strip() == anchor:
            out.append(indent + LINE + "\n")
    return "".join(out)


def run(name, conf, setting="y", el="9", ssl=OSSL, args="--prefix=/usr/local/nginx", policy="DEFAULT",
        fips="0", groups=EL9_GROUPS, ldd="/lib64/libssl.so.3", allow="y", extra=None, env=None,
        backup_ok=True, func="nginx_pq_groups_update", locald=("nss-p11-kit.config",), conf_kind="file"):
    with tempfile.TemporaryDirectory(prefix="pq-groups-") as tmp:
        work = Path(tmp)
        for d in ("local/sbin", "local/nginx/conf/conf.d", "local/nginx/conf/acmevhostbackup", "bin", "locald"):
            (work / d).mkdir(parents=True)
        for path, text in ((work / "local/sbin/nginx", FAKE_NGINX), (work / "bin/ldd", FAKE_LDD),
                           (work / "bin/update-crypto-policies", FAKE_UCP)):
            path.write_text(text)
            path.chmod(0o755)
        for fname in locald:
            (work / "locald" / fname).write_text("# override\n")
        (work / "fips_enabled").write_text(fips + "\n")
        (work / "opensslcnf.config").write_text(f"MinProtocol = TLSv1.2\nGroups = {groups}\n" if groups else "MinProtocol = TLSv1.2\n")
        if backup_ok:
            backupdir = work / "backup"
        else:
            backupdir = work / "notadir"
            backupdir.write_text("blocks mkdir\n")
        for fname, text in (extra or {}).items():
            (work / "local/nginx/conf" / fname).write_text(text.replace("/usr/local/", str(work / "local") + "/"))
        cfile = work / "local/nginx/conf/nginx.conf"
        if conf is not None:
            data = conf.replace("/usr/local/", str(work / "local") + "/").encode()
            if conf_kind == "symlink":
                (work / "real.conf").write_bytes(data)
                cfile.symlink_to(work / "real.conf")
            else:
                cfile.write_bytes(data)
        elif conf_kind == "dir":
            cfile.mkdir()
        code = (helper + "\n" + interlock).replace("/usr/local/", str(work / "local") + "/") \
            .replace("/proc/sys/crypto/fips_enabled", str(work / "fips_enabled")) \
            .replace("/etc/crypto-policies/back-ends/opensslcnf.config", str(work / "opensslcnf.config")) \
            .replace("/etc/crypto-policies/local.d", str(work / "locald"))
        script = (f"NGINX_PQ_GROUPS='{setting}' CENTOS_NINE='{el}' NGINX_ALLOWOVERRIDE='{allow}' "
                  f"NGINXBACKUPDIR='{backupdir}' NGINXTOP_DIR='{work / 'local/nginx'}'\n{func}\n")
        e = {"PATH": f"{work / 'bin'}:{os.environ['PATH']}", "LC_ALL": "C", "work": str(work),
             "NGX_SSL": ssl, "NGX_ARGS": args, "POLICY": policy, "LDD_SSL": ldd,
             "PQLINE": LINE.replace("/usr/local/", str(work / "local") + "/")}
        if "TMPDIR" in os.environ:
            e["TMPDIR"] = os.environ["TMPDIR"]
        e.update(env or {})
        result = subprocess.run([bash], input=code + "\n" + script, text=True, env=e, cwd=work,
                                capture_output=True, timeout=20)
        target = work / "real.conf" if conf_kind == "symlink" else cfile
        after = target.read_bytes().decode().replace(str(work / "local") + "/", "/usr/local/") if target.is_file() else None
        assert conf_kind != "symlink" or cfile.is_symlink(), (name, "symlink replaced")
        calls = (work / "calls").read_text() if (work / "calls").exists() else ""
        backups = sorted(p.name for p in (work / "backup/pq-groups").glob("*")) if (work / "backup/pq-groups").exists() else []
        leftovers = [p.name for p in (work / "local/nginx/conf").glob(".nginx.conf.pq.*")]
        assert not leftovers, (name, leftovers)
        return result.returncode, result.stdout + result.stderr, after, calls, backups


def check(name, got, rc=0, conf=None, has=(), lacks=(), calls_lack=(), calls_has=(), nbackups=None):
    code, out, after, calls, backups = got
    assert code == rc, (name, "rc", code, out)
    if conf is not None:
        assert after == conf, (name, "conf", repr(after), out)
    for s in has:
        assert s in out, (name, "missing output", s, out)
    for s in lacks:
        assert s not in out, (name, "unexpected output", s, out)
    for s in calls_lack:
        assert s not in calls, (name, "unexpected nginx call", s, calls)
    for s in calls_has:
        assert s in calls, (name, "missing nginx call", s, calls)
    if nbackups is not None:
        assert len(backups) == nbackups, (name, "backups", backups)


B = base()
MANAGED = added(B)
CRLF = B.replace("\n", "\r\n")

# default path: setting off, no marker: nothing runs, not even nginx -V
check("off", run("off", B, setting="n"), conf=B, calls_lack=("nginx -V", "nginx -T"))
check("off-missing-conf", run("off-missing", None, setting="n"), lacks=("NGINX_PQ_GROUPS",))
# add: every condition holds; the candidate is tested before it replaces nginx.conf
check("add", run("add", B), conf=MANAGED, has=("added the post-quantum",), nbackups=1, calls_has=("nginx -t -q -c",))
tab = base(anchor="\tinclude /usr/local/nginx/conf/ssl_include.conf;  # tls")
check("add-tab-indent", run("addtab", tab), conf=added(tab, indent="\t"))
check("add-crlf", run("add-crlf", CRLF), conf=MANAGED.replace("\n", "\r\n"), has=("added",))
check("add-running-with", run("runwith", B, ssl="OpenSSL 3.2.2 4 Jun 2024 (running with OpenSSL 3.5.9 29 Sep 2026)"), conf=MANAGED)
check("add-ecdhparameters-automatic", run("ecdhauto", B, extra={"conf.d/a.conf": "ssl_conf_command ECDHParameters automatic;\n"}), conf=MANAGED)
check("add-under-set-u", run("setu", B, func="set -u; nginx_pq_groups_update"), conf=MANAGED)
quoted_fake = base(body="  log_format q '\ninclude /usr/local/nginx/conf/ssl_include.conf;\n  ';\n")
check("add-skips-quoted-anchor", run("quoted", quoted_fake), conf=added(base()).replace(
    "  server {", "  log_format q '\ninclude /usr/local/nginx/conf/ssl_include.conf;\n  ';\n  server {", 1))
only_quoted = ("user nginx;\nevents {}\nhttp {\n  log_format q '\ninclude /usr/local/nginx/conf/ssl_include.conf;\n  ';\n"
               "  server { listen 80; }\n}\n")
check("quoted-anchor-only", run("quotedonly", only_quoted), conf=only_quoted, has=("exactly one",))
# managed line: kept when every condition holds; another group setting is named, not removed
check("keep", run("keep", MANAGED), conf=MANAGED, lacks=("NGINX_PQ_GROUPS",), nbackups=0)
check("keep-note-conflict", run("keepnote", MANAGED, extra={"conf.d/a.conf": "ssl_conf_command Groups X25519;\n"}),
      conf=MANAGED, has=("note: ssl_conf_command sets key exchange groups",))
# removals: opt-out, CRLF, policy, FIPS, --check, local.d, library, groups, OS, even with NGINX_ALLOWOVERRIDE='n'
check("optout-remove", run("optout", MANAGED, setting="n"), conf=B, has=("removing", "not 'y'"), nbackups=1)
check("crlf-remove", run("crlfrm", MANAGED.replace("\n", "\r\n"), setting="n"), conf=CRLF, has=("removing",))
check("policy-remove", run("policy", MANAGED, policy="FUTURE"), conf=B, has=("FUTURE",))
check("fips-remove", run("fips", MANAGED, fips="1"), conf=B, has=("FIPS",))
check("check-remove", run("check", MANAGED, env={"UCP_CHECK_RC": "1"}), conf=B, has=("--check",))
check("locald-remove", run("locald", MANAGED, locald=("opensslcnf-tls.config",)), conf=B, has=("OpenSSL policy overrides",))
check("awslc-remove", run("awslc", MANAGED, ssl=AWSLC), conf=B, has=("AWS-LC",))
check("groups-remove", run("groups", MANAGED, groups="*X25519MLKEM768:X25519"), conf=B, has=("not the known EL9 DEFAULT",))
check("el10-remove", run("el10", MANAGED, el=""), conf=B, has=("not EL9",))
check("allowoverride-n-remove", run("aon", MANAGED, setting="n", allow="n"), conf=B, has=("removing",))
check("duplicate-remove", run("dup", added(added(B))), conf=B, has=("duplicate",), nbackups=1)
# a needed removal that fails returns 1 (menu 4 rolls back)
check("remove-backup-fail", run("rmfail", MANAGED, setting="n", backup_ok=False), rc=1, conf=MANAGED, has=("could not back up", "ERROR"))
# opt-out by comment and user-owned lines: never touched
commented = B.replace("  include /usr/local/nginx/conf/ssl_include.conf;\n",
                      "  include /usr/local/nginx/conf/ssl_include.conf;\n  #" + LINE + "\n")
check("commented", run("commented", commented), conf=commented, has=("commented out",))
check("commented-off-silent", run("commented2", commented, setting="n"), conf=commented, lacks=("NGINX_PQ_GROUPS",))
edited = MANAGED.replace("?ffdhe8192;", "?ffdhe8192:X448;")
check("edited", run("edited", edited, setting="n"), conf=edited, has=("edited",))
mixed = added(commented)
check("mixed", run("mixed", mixed), conf=mixed, has=("edited",))
inserver = base(body="  server {\n    " + LINE + "\n  }\n")
check("in-server", run("inserver", inserver), conf=inserver, has=("edited",))
check("marker-in-include", run("incl", B, extra={"conf.d/x.conf": LINE + "\n"}), conf=B, has=("outside",))
# nginx.conf as a symlink or unreadable
check("symlink", run("symlink", MANAGED, setting="n", conf_kind="symlink"), conf=MANAGED, has=("symlink",))
check("not-a-file", run("dir", None, setting="n", conf_kind="dir"), rc=1, has=("cannot read",))
check("missing-on", run("missing", None), has=("not found",))
# not added: conditions, conflicts and anchor problems
check("not-el9", run("el10add", B, el=""), conf=B, has=("not EL9",))
check("awslc", run("awslcadd", B, ssl=AWSLC), conf=B, has=("not on the system OpenSSL",))
check("old-openssl", run("old", B, ssl="OpenSSL 3.2.2 4 Jun 2024"), conf=B, has=("not 3.5+",))
check("source-openssl", run("src", B, args="--with-openssl=../openssl-3.5.9"), conf=B, has=("--with-openssl",))
check("ldd-nonsystem", run("ldd", B, ldd="/usr/local/nginx-dep/lib/libssl.so.3"), conf=B, has=("system libssl",))
check("fips-on", run("fipson", B, fips="1"), conf=B, has=("FIPS",))
check("policy-future", run("future", B, policy="FUTURE"), conf=B, has=("FUTURE",))
check("policy-unknown", run("nopolicy", B, policy=""), conf=B, has=("unknown",))
check("policy-edited", run("checkadd", B, env={"UCP_CHECK_RC": "1"}), conf=B, has=("--check",))
check("locald-override", run("localdadd", B, locald=("nss-p11-kit.config", "opensslcnf-x.config")), conf=B, has=("overrides",))
check("no-groups-line", run("nogroups", B, groups=""), conf=B, has=("no single Groups line",))
check("ecdh-conflict", run("ecdh", B, extra={"conf.d/v.conf": "server {\n  listen 443 ssl;\n  ssl_ecdh_curve X25519:prime256v1;\n}\n"}),
      conf=B, has=("ssl_ecdh_curve set at",))
check("ecdh-conflict-multiline", run("ecdh2", B, extra={"conf.d/v.conf": "server {\n  ssl_ecdh_curve\n    X25519;\n}\n"}),
      conf=B, has=("ssl_ecdh_curve set at",))
check("conf-groups", run("confgrp", B, extra={"conf.d/a.conf": 'ssl_conf_command "Groups" "X25519";\n'}), conf=B, has=("ssl_conf_command sets",))
check("conf-curves-midline", run("midline", B, extra={"conf.d/a.conf": "listen 443 ssl; ssl_conf_command Curves X25519;\n"}), conf=B, has=("ssl_conf_command sets",))
check("quoted-hash-not-comment", run("hash", B, extra={"conf.d/a.conf": "add_header X \"a#b\"; ssl_ecdh_curve X25519;\n"}), conf=B, has=("ssl_ecdh_curve set at",))
oneline = base(anchor="  include /usr/local/nginx/conf/ssl_include.conf; server { listen 81; }")
check("anchor-shared-line", run("oneline", oneline), conf=oneline, has=("exactly one",))
twice = base(body="  include /usr/local/nginx/conf/ssl_include.conf;\n")
check("anchor-twice", run("twice", twice), conf=twice, has=("exactly one",))
inner = "user nginx;\nevents {}\nhttp {\n  server {\n    include /usr/local/nginx/conf/ssl_include.conf;\n  }\n}\n"
check("anchor-in-server", run("inner", inner), conf=inner, has=("exactly one",))
check("allowoverride-n", run("aonadd", B, allow="n"), conf=B, has=("NGINX_ALLOWOVERRIDE",))
check("validate-fail", run("val", B, env={"NGX_VALIDATE_FAIL": "1"}), conf=B, has=("rejects it",))
check("t-fail-kyber", run("tfail", B, env={"NGX_T_FAIL": "1"},
                          extra={"conf.d/old.conf": "ssl_ecdh_curve X25519Kyber768Draft00:X25519;\n"}),
      conf=B, has=("fails nginx -t", "X25519Kyber768Draft00", "nginx -T failed"))
check("t-fail-acme-backup-ignored", run("acme", B, env={"NGX_T_FAIL": "1"},
                                       extra={"acmevhostbackup/old.conf": "ssl_ecdh_curve X25519Kyber768Draft00;\n"}),
      conf=B, has=("fails nginx -t",), lacks=("X25519Kyber768Draft00",))
# a candidate that fails nginx -t never replaces nginx.conf
check("candidate-t-fail", run("tline", B, env={"NGX_T_FAIL_WITH_LINE": "1"}), conf=B,
      has=("nginx -t failed with the post-quantum line", "left unchanged"), nbackups=1)
check("add-backup-fail", run("addbak", B, backup_ok=False), conf=B, has=("could not back up",))
# warnings on a failed menu 4 (diagnostic only)
check("warn-awslc-conf", run("warn", B, ssl=AWSLC, func="nginx_pq_groups_warnings",
                             extra={"conf.d/a.conf": "ssl_conf_command Options PrioritizeChaCha;\n"}),
      conf=B, has=("does not support ssl_conf_command",))
check("warn-managed-on-awslc", run("warn2", MANAGED, ssl=AWSLC, func="nginx_pq_groups_warnings"),
      conf=MANAGED, has=("needs the system OpenSSL 3.5+",))
check("warn-slash-old", run("warn3", B, ssl="OpenSSL 3.2.2 4 Jun 2024", func="nginx_pq_groups_warnings",
                            extra={"conf.d/a.conf": "ssl_ecdh_curve X25519MLKEM768/X25519;\n"}),
      has=("need OpenSSL 3.5+",), lacks=("need OpenSSL 3.3+",))
check("warn-clean", run("warn4", B, func="nginx_pq_groups_warnings"), lacks=("rejects",))
# restore interlock (tools/nginx-binary-backup.sh)
check("restore-ok", run("r1", B, func="pq_groups_restore_check"), rc=0)
check("restore-commented-ok", run("r2", commented, func="pq_groups_restore_check"), rc=0)
check("restore-managed-refused", run("r3", MANAGED, func="pq_groups_restore_check"), rc=1, has=("nginx.conf:",))
check("restore-moved-refused", run("r4", B, func="pq_groups_restore_check", extra={"conf.d/x.conf": "  " + LINE + "\n"}),
      rc=1, has=("conf.d/x.conf:1:",))
check("restore-acme-backup-ok", run("r5", B, func="pq_groups_restore_check", extra={"acmevhostbackup/x.conf": LINE + "\n"}), rc=0)
check("restore-missing-refused", run("r6", None, func="pq_groups_restore_check"), rc=1, has=("cannot read",))

print("PASS: NGINX_PQ_GROUPS helpers and restore interlock: add, keep, remove, opt-out, user-owned, conditions, "
      "conflicts, quoting, anchors, symlinks, backups, warnings")
