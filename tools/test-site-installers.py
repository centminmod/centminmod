#!/usr/bin/env python3
"""Run nv, nvwp and menus 2 and 22 from start to end in a temporary directory.

The real source is copied with every absolute path moved below that directory, and PATH holds only
stub commands and plain text tools, so no server file or service is touched. Needs no packages.
"""
from concurrent.futures import ThreadPoolExecutor
import functools
import locale
import os
from pathlib import Path
import pty
import re
import resource
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
BASH = shutil.which("bash")
HOST = "site.example.org"
MAINHOST = "host.example.org"
CMM = "/usr/local/src/centminmod"
LOGS = "/root/centminlogs"
ORDERS = {"le": "", "led": "d", "lelive": "live", "lelived": "lived"}
WP_ORDERS = {"le": "wptest", "led": "wptestd", "lelive": "wplive", "lelived": "wplived"}
RESULT = re.compile(r"^INSTALL_RESULT host=(\S+) site=(ok|failed) app=(ok|partial|failed|none) tls=(ok|failed|none)$", re.M)
SECRETS = ("ADMIN-secret-1", "FTP-secret-2", "PWGEN-secret-3")
TOOLS = ("awk basename bash cat chmod cp cut date dirname echo env expr find grep head id ln ls mkdir mktemp mv od perl "
         "readlink rm rmdir sed sh sort stat tail touch tr uniq uname wc xargs").split()
STUBS = ("bc cf-update chkconfig chown cracklib-check crontab csf curl dig dnf dos2unix fail2ban-client "
         "flock git hostname idn ifconfig ip ipcalc jq mail mysql mariadb-admin nginx openssl ping ping6 ps pure-pw pwgen "
         "qrencode rpm sendmail service sleep ss sysctl systemctl wget wp yum").split()

# Every stub logs its command line, then fails when it matches a STUB_FAIL line: a shell pattern,
# or N@pattern to fail from the Nth matching call on, N-M@pattern to stop failing after the Mth. nginx -t fails while a vhost file matches
# STUB_BAD, and nginx does not start while one matches STUB_PORT, as when another program has the port.
# A STUB_KILL line gets a signal: TERM for the installer's shell, or STUB_SIGNAL for the whole group, as
# Ctrl+C and a closed terminal do.
STUB = r'''#!%(bash)s
name=${0##*/}
line="$name $*"
root=%(root)s
printf '%%s\n' "$line" >> "$root/calls"
out() {
case "$line" in
  'nginx -V') echo 'nginx version: nginx/1.31.6 --with-http_v2_module '"${STUB_MODULES:-}" ;;
  'nginx -v') echo 'nginx version: nginx/1.31.6' ;;
  idn*) sed 's/b\xc3\xbccher/xn--bcher-kva/' ;;
  jq*) cat >/dev/null; echo 192.0.2.10 ;;
  cracklib-check*) while IFS= read -r l; do case $l in weak*|'') echo "$l: it is too short" ;; *) echo "$l: OK" ;; esac; done ;;
  pwgen*) echo PWGEN-secret-3 ;;
  'pure-pw useradd'*) cat > "$root/ftp-stdin" ;;
  yum*install*pure-ftpd*) [ -e "$root/usr/bin/pure-pw" ] || ln -s "$root/usr/bin/_stub" "$root/usr/bin/pure-pw" ;;
  dos2unix) cat ;;
  'crontab -l') cat "$root/cron" 2>/dev/null ;;
  'crontab '*) cat "${line#* }" > "$root/cron.new"; mv "$root/cron.new" "$root/cron" ;;
  'openssl rand -base64 '*) printf '%%*s\n' $(( ${line##* } * 4 / 3 )) '' | tr ' ' R ;;
  'systemctl is-enabled'*) echo disabled ;;
  'wp plugin get cache-enabler'*) echo 1.8.17 ;;
  'wp option get'*) echo '{}' ;;
  'wp core download'*) : > wp-content-marker; mkdir -p wp-content/plugins/cache-enabler; : > readme.html ;;
  'wp core config'*) printf '%%s\n' "\$table_prefix = 'wp_';" "define( 'DB_HOST', 'localhost' );" "define( 'DB_COLLATE', '' );" > wp-config.php ;;
  sendmail*|mail*)
    { printf '%%s\n' "$line"; cat; } > "$root/mail"
    ls -lAR "$root/tmp" > "$root/tmp-at-mail" ;;
esac
}
case "$line" in
  'openssl'*-keyout*|'openssl'*-out*)
    while [ $# -gt 0 ]; do case $1 in -out|-keyout) echo stub > "$2"; shift ;; esac; shift; done ;;
  'systemctl is-active'*) out; exit 3 ;;
esac
fail=0
why="other.test.conf:7"
vhosts() { [ "$1" ] && ls "$root/usr/local/nginx/conf/conf.d" | while read -r f; do case $f in $1) echo "$f" ;; esac; done; }
case "$line" in
  'nginx -t')
    [ ! "$(vhosts "${STUB_BAD:-}")" ] || { fail=1; why="$(vhosts "$STUB_BAD" | head -1):3"; }
    [ ! -e "$root/killed" ] || [ ! "$(vhosts "${STUB_BAD_LATE:-}")" ] || { fail=1; why="$(vhosts "$STUB_BAD_LATE" | head -1):3"; }
    # another run for the same name is faster
    if [ "${STUB_CLAIM:-}" ] && [ "$(grep -c '^nginx -t$' "$root/calls")" = 2 ]; then
      mkdir -p "$root/home/nginx/domains/$STUB_CLAIM" "$root/proc/4711"; echo "4711 2026-12-24 01:02:03" > "$root/home/nginx/domains/$STUB_CLAIM/.site_install"
      printf 'bash\0/usr/bin/nv\0' > "$root/proc/4711/cmdline"
    fi ;;
  'wp core download'*)
    # what nginx -t would miss while WordPress is being installed
    sed -n 's/^ *include \([^;]*\);.*/\1/p' "$root"/usr/local/nginx/conf/conf.d/*.conf | sort -u | while read -r f; do [ -e "$f" ] || echo "$f"; done > "$root/missing" ;;
  'service nginx '*start) [ ! "$(vhosts "${STUB_PORT:-}")" ] || fail=1 ;;
esac
[ ! "${STUB_FAIL:-}" ] || while IFS= read -r p; do
  from=1 to=99999
  case $p in [0-9]*@*) from=${p%%%%@*}; p=${p#*@}; case $from in *-*) to=${from#*-}; from=${from%%-*} ;; esac ;; esac
  # shellcheck disable=SC2254
  case "$line" in $p)
    n=0
    while IFS= read -r l; do case "$l" in $p) n=$((n+1)) ;; esac; done < "$root/calls"
    [ "$n" -lt "$from" ] || [ "$n" -gt "$to" ] || fail=1 ;;
  esac
done <<STUB_END
${STUB_FAIL:-}
STUB_END
if [ "$fail" = 1 ]; then
  case "$line" in 'nginx -t') echo "nginx: [warn] conflicting server name in $root/usr/local/nginx/conf/conf.d/any.conf:1"; echo "nginx: [emerg] unknown directive \"oops\" in $root/usr/local/nginx/conf/conf.d/$why" ;; esac
  echo "stub failure: $name"; exit 1
fi
if [ "${STUB_KILL:-}" ]; then case "$line" in $STUB_KILL) : > "$root/killed"; [ "${STUB_SIGNAL:-}" ] && kill "-$STUB_SIGNAL" 0; kill -${STUB_KILL_WITH:-TERM} $PPID; exit 0 ;; esac; fi
out
exit 0
'''

# As addons/acmetool.sh: a HTTPS default order switches the vhosts before it asks for a certificate.
ACMETOOL = r'''#!%(bash)s
root=%(root)s
printf 'acmetool %%s\n' "$*" >> "$root/calls"
echo "order for $2"
[ "${STUB_ACME:-ok}" != early ] || exit 1
case "${3:-}" in d|lived|wptestd|wplived) rm -f "$root/usr/local/nginx/conf/conf.d/$2.conf" ;; esac
[ "${STUB_ACME:-ok}" != kill ] || { : > "$root/killed"; [ "${STUB_SIGNAL:-}" ] && kill "-$STUB_SIGNAL" 0; kill -TERM $PPID; }
[ "${STUB_ACME:-ok}" = ok ]
'''

TEE = r'''#!%(bash)s
for f; do
  if [ "${STUB_TEE:-}" ]; then case "$f" in $STUB_TEE) cat; echo "tee: $f: No space left on device" >&2; exit 1 ;; esac; fi
done
exec %(tee)s "$@"
'''

# timeout SECONDS COMMAND...: STUB_HANG=N makes nginx -t hang from its Nth call on
TIMEOUT = r'''#!%(bash)s
shift
if [ "${STUB_HANG:-}" ] && [ "$*" = "nginx -t" ] && [ "$(grep -c '^nginx -t$' "%(root)s/calls")" -ge "$((STUB_HANG - 1))" ]; then
  echo "nginx -t hangs" >> "%(root)s/hangs"; exit 124
fi
exec "$@"
'''

SED_MAC = r'''#!%(bash)s
if [ "$1" = -i ]; then shift; exec %(sed)s -i '' "$@"; fi
exec %(sed)s "$@"
'''

PATHS = re.compile(r"(?<![\w.}\-$])/(?=(?:usr|etc|home|root|tmp|var|svr-setup|proc|run|sys)(?:/|\b))")


try:
    locale.setlocale(locale.LC_ALL, "en_US.UTF-8")
    LOCALE = "en_US.UTF-8"
except locale.Error:
    # a small container has no en_US.UTF-8, and the stubs would warn about it in the nginx -v output
    LOCALE = "C.UTF-8"


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


@functools.lru_cache(maxsize=None)
def moved(text):
    """The source with every absolute path below @ROOT@."""
    text = text.replace(r"\/usr\/", r"@ESCAPED@\/usr\/").replace(":/sbin:/bin:", ":")
    text = PATHS.sub("@ROOT@/", text)
    left = PATHS.search(text.replace("@ROOT@/", "@"))
    assert left is None, "a path stayed outside the test directory: " + text[left.start():left.start() + 60]
    assert not re.search(r"^export PATH=.*[:\"]/", text, re.M)
    return text.replace("#!/bin/bash", "#!" + BASH).replace("en_US.UTF-8", LOCALE)


def function(source, name):
    return re.search(r"^" + name + r" ?\(\) ?\{.*?^\}\n", source, re.M | re.S).group()


def arm(source, label, count=1):
    """The body of one case arm of the real menu or command line dispatcher."""
    found = re.findall(r"^        " + re.escape(label) + r"\)\n.*?^        ;;", source, re.M | re.S)
    assert len(found) == count, (label, len(found))
    return found[0]


class Run:
    def __init__(self, result, box):
        self.code = result.returncode
        self.raw = result.stdout
        self.out = re.sub(r"\x1b(?:\[[0-9;]*m|\(B)", "", self.raw)
        self.box = box
        self.calls = (box.root / "calls").read_text() if (box.root / "calls").exists() else ""
        # at the start of a line even after a colour reset
        self.results = RESULT.findall(self.raw)


class Box:
    """A server in a temporary directory."""

    def __init__(self):
        self.root = Path(tempfile.mkdtemp(prefix="cmm-sites.")).resolve()
        r = self.root
        for name in ("usr/bin", "usr/sbin", "usr/local/bin", "usr/local/sbin", "usr/local/nginx/conf/conf.d",
                     "usr/local/nginx/conf/ssl", "usr/local/nginx/html", "home/nginx/domains", "etc/centminmod", "root/centminlogs",
                     "root/tools", "tmp", "proc", "svr-setup", CMM[1:] + "/addons", CMM[1:] + "/inc", CMM[1:] + "/tools",
                     CMM[1:] + "/htdocs/custom_errorpages"):
            (r / name).mkdir(parents=True, exist_ok=True)
        values = {"bash": BASH, "root": str(r), "tee": shutil.which("tee"), "sed": shutil.which("sed")}
        for tool in TOOLS:
            if shutil.which(tool):
                (r / "usr/bin" / tool).symlink_to(shutil.which(tool))
        self.script("usr/bin/tee", TEE % values)
        self.script("usr/bin/timeout", TIMEOUT % values)
        if os.uname().sysname == "Darwin":
            (r / "usr/bin/sed").unlink()
            self.script("usr/bin/sed", SED_MAC % values)
        self.script("usr/bin/tput", "#!/bin/sh\nprintf '\\033(B\\033[m'\n")
        self.script("usr/bin/_stub", STUB % values)
        for stub in STUBS:
            (r / "usr/bin" / stub).symlink_to(r / "usr/bin/_stub")
        for name in ("usr/sbin/cracklib-check", "usr/sbin/sendmail", CMM[1:] + "/tools/cf-authenticated-origin-cert-update.sh"):
            (r / name).symlink_to(r / "usr/bin/_stub")
        self.script(CMM[1:] + "/addons/acmetool.sh", ACMETOOL % values)
        self.script("usr/local/nginx/conf/htpasswd.sh", "#!" + BASH + "\n: > \"$2\"\n")
        self.put(CMM[1:] + "/htdocs/custom_errorpages/404.html", "404\n")
        self.put("etc/redhat-release", "AlmaLinux release 9.6 (Sage Margay)\n")
        self.put("etc/almalinux-release", "AlmaLinux release 9.6 (Sage Margay)\n")
        self.put("etc/os-release", 'VERSION_ID="9.6"\n')
        for name in ("etc/csf/csf.conf", "etc/pure-ftpd/pure-ftpd.conf", "etc/pki/pure-ftpd/none"):
            self.put(name, "\n")
        self.put("proc/cpuinfo", "model name : test\ncpu MHz : 1\n")
        self.put("usr/local/nginx/conf/nginx.conf", "http {\n}\n")
        self.put("usr/local/nginx/conf/php.conf", "\n")
        self.put("usr/local/nginx/conf/conf.d/virtual.conf", "server_name " + MAINHOST.title() + ";\n")
        self.put(CMM[1:] + "/centmin.sh", "OPENSSL_VERSION='3.5.0'\n")
        for name in ("inc/site_install.inc", "inc/nginx_addvhost.inc", "inc/wpsetup.inc", "inc/letsdebug.inc",
                     "inc/nginx_logformat.inc", "tools/nv.sh", "tools/nvwp.sh"):
            self.put(CMM[1:] + "/" + name, self.moved(read(name)))
        (r / CMM[1:] / "tools/nv.sh").chmod(0o755)
        for name in ("centmin.sh", "centmin-cli.sh"):
            self.dispatcher(name)

    def close(self):
        shutil.rmtree(str(self.root), ignore_errors=True)

    def put(self, name, text):
        path = self.root / name.lstrip("/")
        path.parent.mkdir(parents=True, exist_ok=True)
        # never through a link: the plain tools are links to the real ones of this machine
        if path.is_symlink():
            path.unlink()
        path.write_text(text, encoding="utf-8")
        return path

    def script(self, name, text):
        self.put(name, text).chmod(0o755)

    def moved(self, text):
        root = str(self.root)
        return moved(text).replace("@ROOT@", root).replace("@ESCAPED@", root.replace("/", r"\/"))

    def dispatcher(self, name):
        """The real case arms with the functions they need, in place of the rest of centmin.sh."""
        source = read(name)
        lines = ["#!" + BASH, "SCRIPT_DIR=" + str(self.root) + CMM, "CUR_DIR=$SCRIPT_DIR", "CENTMINLOGDIR=" + str(self.root) + LOGS,
                 "CONFIGSCANBASE=" + str(self.root) + "/etc/centminmod", "SCRIPT_VERSION=141.00beta01 CMSDEBUG=n DT=$(date +%d%m%y-%H%M%S)",
                 "NGINX_VHOSTSSL=y CENTOS_NINE=9 PHP_PID_PATHDIR=/x boldyellow= boldgreen= boldwhite=",
                 "CACHE_ENABLER_LEGACY_CACHE=n VPS_GEOIPCHECK_V4=y VPS_IPSIX_CHECK_DISABLE=y",
                 "ALIAS_MYSQL=mysql ALIAS_MYSQLADMIN=mariadb-admin Reset='tput sgr0'",
                 "[[ -f $CONFIGSCANBASE/custom_config.inc ]] && . $CONFIGSCANBASE/custom_config.inc",
                 "cecho() { echo -e \"$2$1\"; $Reset; return; }",
                 # as in the real script
                 "trap 'exit 1' HUP INT TERM TSTP",
                 "centminlog() { :; }; nginx_httptwo_directive() { :; }; pureftpinstall() { echo 'pureftpinstall' >> " + str(self.root) + "/calls; }",
                 ". $SCRIPT_DIR/inc/nginx_logformat.inc; . $SCRIPT_DIR/inc/letsdebug.inc",
                 ". $SCRIPT_DIR/inc/nginx_addvhost.inc",
                 "menu2_sslvhost=$(declare -f sslvhost)",
                 ". $SCRIPT_DIR/inc/wpsetup.inc",
                 self.moved(function(source, "cmservice")),
                 "wp_php_preflight() { :; }; wp_uninstall_vhostcheck() { :; }",
                 "wpinstall() { echo wpinstall >> " + str(self.root) + "/calls; }",
                 "wp_php_select() { [[ -z $WP_PHPSLOT ]] && return 0; [[ $WP_PHPSLOT = 84 ]] || return 1; WP_PHPSLOT_ID=84; }",
                 "php_slot_lock() { :; }; php_slot_unlock() { :; }",
                 "php_slot_vhost_switch() { echo \"php_slot_vhost_switch $*\" >> " + str(self.root) + "/calls; [[ $STUB_SLOT != fail ]]; }",
                 "if [[ $1 = menu ]]; then for option in $2; do case \"$option\" in",
                 self.moved(arm(source, "2|addvhost")), self.moved(arm(source, "22|addwpvhost")),
                 # the real menu would read what is left of the fed answers
                 "esac; echo MENU_RETURNED; done; [[ -t 0 ]] || while read -r left; do echo \"LEFT=[$left]\"; done; else case \"$1\" in",
                 self.moved(arm(source, "addvhost")),
                 self.moved(arm(source, "addwpvhost")) if name == "centmin-cli.sh" else "",
                 "esac; echo NOT_REACHED; fi", "exit 0", ""]
        self.script(CMM[1:] + "/" + name, "OPENSSL_VERSION='3.5.0'\n" + "\n".join(lines[1:]) if name == "centmin.sh" else "\n".join(lines))

    def config(self, **values):
        self.put("etc/centminmod/custom_config.inc", "".join("%s='%s'\n" % item for item in values.items()))

    def run(self, *command, stdin="", limit=4000000, **env):
        """A run that repeats itself for ever ends at the file size limit, for its output as for each log."""
        calls = self.root / "calls"
        if calls.exists():
            calls.unlink()
        r = str(self.root)
        base = {"PATH": ":".join(r + "/usr/" + name for name in ("local/bin", "local/sbin", "bin", "sbin")), "HOME": r + "/root",
                "TMPDIR": r + "/tmp", "LC_ALL": "C", "TERM": "xterm"}
        def limits():
            resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit))
            resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

        with (self.root / "output").open("wb") as output:
            process = subprocess.Popen([BASH, r + CMM + "/" + command[0], *command[1:]], cwd=r + "/root", env={**base, **env}, stdin=subprocess.PIPE,
                                       stdout=output, stderr=subprocess.STDOUT, preexec_fn=limits, start_new_session=True)
            try:
                process.communicate(stdin.encode("utf-8"), timeout=60)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
                raise
        text = (self.root / "output").read_text(encoding="utf-8", errors="replace")
        result = subprocess.CompletedProcess(command, process.returncode, text)
        return Run(result, self)

    def nv(self, *args, **env):
        return self.run("tools/nv.sh", *args, **env)

    def nvwp(self, *args, **env):
        if not args:
            args = ("-d", HOST, "-e", "admin@example.org", "-s", env.pop("ssl", "y"))
        return self.run("tools/nvwp.sh", *args, **env)

    def tree(self):
        return sorted((str(p.relative_to(self.root)), p.is_file() and p.read_bytes()) for part in ("home", "usr/local/nginx")
                      for p in (self.root / part).rglob("*"))


class Case(unittest.TestCase):
    def setUp(self):
        self.box = Box()
        self.addCleanup(self.box.close)
        self.box.config(LETSENCRYPT_DETECT="y", VPS_IPSIX_CHECK_DISABLE="y", PUREFTPD_DISABLED="y")

    def fresh(self, **config):
        self.box.close()
        self.setUp()
        if config:
            self.box.config(**{**dict(LETSENCRYPT_DETECT="y", VPS_IPSIX_CHECK_DISABLE="y", PUREFTPD_DISABLED="y"), **config})

    def expect(self, run, code, site="ok", app="none", tls="none", host=HOST):
        """Exit status, exactly one result line, and no success text beside a failure."""
        detail = "\n" + run.out[-3500:]
        self.assertEqual(run.code, code, detail)
        self.assertEqual(run.out.count("INSTALL_RESULT"), 1, detail)
        self.assertEqual(run.results, [(host, site, app, tls)], detail)
        self.assertNotIn("command not found", run.out)
        self.assertNotIn("syntax error", run.out)
        self.assertNotIn("NOT_REACHED", run.out)
        self.assertNotIn("LEFT=", run.out)
        if site == "failed":
            for text in ("created successfully", "setup successfully", " Wordpress Installed"):
                self.assertNotIn(text, run.out)
        if tls == "failed":
            self.assertNotRegex(run.out, r"vhost ssl for \S+ created successfully")
        self.assertFalse("failed" in (site, app) and code not in (1, 2) and "MENU_RETURNED" not in run.out, detail)
        if app == "failed":
            self.assertNotIn("wordpress setup successfully", run.out)
        if tls == "ok":
            self.assertRegex(run.out, r"vhost ssl for \S+ created successfully")
        for text in SECRETS:
            self.assertNotIn(text, "".join(line for line in run.out.splitlines() if "INSTALL_RESULT" in line))
        # last line, apart from what the shell that reads PIPESTATUS adds
        last = [line for line in run.out.splitlines() if line and line != "MENU_RETURNED" and "setup log is incomplete" not in line
                and not line.startswith("tee: ")][-1]
        self.assertTrue(last.startswith("INSTALL_RESULT "), detail)
        return run


    def set_aside(self, run, ends):
        """The vhost files of this run no longer count for nginx, and the text says where they are."""
        conf = self.box.root / "usr/local/nginx/conf/conf.d"
        self.assertEqual([p.name for p in conf.glob(HOST + "*.conf")], [], run.out[-2500:])
        for end in ends:
            self.assertTrue((conf / (HOST + end)).is_file(), (end, run.out[-2500:]))
            self.assertIn(" %s/%s%s\n" % (conf, HOST, end), run.out)
        self.assertIn("Commands to remove what is left of " + HOST, run.out)

    def ftp_created(self, run):
        """The FTP user got the password that the run shows, and never an empty one."""
        shown = re.search(r"^FTP password created for %s : (.*)$" % HOST, run.out, re.M)
        self.assertTrue(shown and len(shown.group(1)) >= 8, run.out[-3000:])
        self.assertEqual((self.box.root / "ftp-stdin").read_text(), (shown.group(1) + "\n") * 2)
        self.assertIn("pure-pw useradd ftpuser -u nginx -g nginx -d %s/home/nginx/domains/%s\n" % (self.box.root, HOST), run.calls)
        # without mkdb Pure-FTPd still accepts the password of a removed user
        scripts = "".join(p.read_text() for p in (self.box.root / "root/tools").glob("wp_uninstall_*"))
        removal = [line for line in (run.out + scripts).splitlines() if "pure-pw userdel" in line]
        self.assertTrue(removal, run.out[-3000:])
        for line in removal:
            self.assertRegex(line, r"pure-pw userdel ftpuser( >/dev/null 2>&1)? && pure-pw mkdb( >/dev/null 2>&1)?$")

    def ftp_setup(self, run):
        """Menus 2 and 22 set up Pure-FTPd once, before they add its user."""
        self.assertEqual(re.findall(r"(?m)^(pureftpinstall|pure-pw useradd)\b", run.calls), ["pureftpinstall", "pure-pw useradd"])

    def ftp_failed(self, run, added):
        """No FTP login is shown as created. Without a new user, no command removes the user of that name."""
        self.assertIn("FTP username for %s FAILED" % HOST, run.out)
        self.assertNotIn("FTP username created", run.out)
        self.assertNotIn("FTP password created", run.out)
        self.assertIn("do not add the site again", run.out)
        scripts = "".join(p.read_text() for p in (self.box.root / "root/tools").glob("wp_uninstall_*"))
        self.assertEqual("pure-pw userdel ftpuser" in run.out + scripts, added)
        self.assertEqual(list((self.box.root / LOGS[1:]).glob("*-logins-ftp.log")), [])


class Status(unittest.TestCase):
    """inc/site_install.inc alone."""

    def shell(self, script, **env):
        return subprocess.run([BASH, "-c", "nginx() { [[ ! $NGINX_BAD ]]; }; timeout() { shift; \"$@\"; }; cecho() { echo \"$1\"; }\n. inc/site_install.inc\n" + script], cwd=str(ROOT),
                              env={**os.environ, **env}, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=20)

    def test_log_status(self):
        for setup, log, expected in ((0, 0, 0), (1, 0, 1), (2, 0, 2), (74, 0, 74), (75, 0, 75), (0, 1, 74), (1, 1, 1), (2, 1, 2),
                                     (75, 1, 75), (74, 1, 74), (143, 0, 1), (141, 141, 1), (4, 0, 1)):
            result = self.shell("(exit %d) | (exit %d)\nsite_install_status \"${PIPESTATUS[@]}\"" % (setup, log))
            self.assertEqual(result.returncode, expected, (setup, log, result.stdout))
            self.assertEqual("setup log is incomplete" in result.stdout, log != 0)

    def test_late_control_c(self):
        result = self.shell("trap 'exit 1' INT\ntrue | sh -c 'kill -INT $$'\nsite_install_status \"${PIPESTATUS[@]}\"; echo WENT_ON")
        self.assertEqual((result.returncode, "WENT_ON" in result.stdout), (-signal.SIGINT, False), result.stdout)

    def test_every_way_out(self):
        ready = "INSTALL_SITE=ok INSTALL_APP=ok INSTALL_TLS=ok; "
        for body, code, line in ((ready, 0, "site=ok app=ok tls=ok"), (ready + "false", 0, "site=ok app=ok tls=ok"),
                                 (ready + "exit", 1, "site=failed app=failed tls=ok"), (ready + "exit 0", 1, "site=failed app=failed tls=ok"),
                                 (ready + "kill -TERM $BASHPID", 1, "site=failed app=failed tls=ok"),
                                 (ready + "NGINX_BAD=1", 75, "site=ok app=ok tls=ok"),
                                 (ready + "INSTALL_APP=failed", 1, "site=ok app=failed tls=ok"),
                                 (ready + "INSTALL_TLS=failed", 75, "site=ok app=ok tls=failed"),
                                 (ready + "INSTALL_PART=failed", 75, "site=ok app=partial tls=ok"),
                                 (ready + "INSTALL_PART=ftp", 75, "site=ok app=ok tls=ok"),
                                 (ready + "INSTALL_LOG=failed", 74, "site=ok app=ok tls=ok"),
                                 (ready + "INSTALL_LOG=failed INSTALL_TLS=failed", 75, "site=ok app=ok tls=failed"),
                                 ("return 0", 1, "site=failed app=none tls=none"), ("exit", 1, "site=failed app=none tls=none"),
                                 ("INSTALL_SITE=invalid; exit 2", 2, "site=failed app=none tls=none")):
            result = self.shell("f() { vhostname=a.example; %s\n}\n{ site_install_run f; } | cat\n"
                                "site_install_status \"${PIPESTATUS[@]}\"" % body)
            self.assertEqual(result.returncode, code, (body, result.stdout))
            self.assertEqual(re.findall("^INSTALL_RESULT .*$", result.stdout, re.M), ["INSTALL_RESULT host=a.example " + line], body)

    def test_state_is_not_inherited(self):
        result = self.shell("export INSTALL_SITE=ok INSTALL_APP=ok INSTALL_DONE=y\nsite_install_run true")
        self.assertEqual((result.returncode, "host=none site=failed app=none" in result.stdout), (1, True), result.stdout)

    def test_ftp_user(self):
        # pure-pw itself accepts an empty password with exit status 0
        script = ("pure-pw() { echo \"CALL $*\"; [[ $1 != useradd ]] || cat; [[ $1 != \"$FAIL\" ]]; }\n"
                  "vhostname=a.example ftpuser=joe PUREUSER=nginx PUREGROUP=nginx INSTALL_PART=ok ftppass='%s' FAIL=%s\n"
                  "site_install_ftp; echo \"$INSTALL_FTP $INSTALL_PART\"")
        user = "CALL useradd joe -u nginx -g nginx -d /home/nginx/domains/a.example\n"
        for password, fail, expected in (("", "-", "nouser ftp\n"), ("a\\b c%", "-", user + "a\\b c%\na\\b c%\nCALL mkdb\nok ok\n"),
                                         ("x", "useradd", user + "x\nx\nnouser ftp\n"), ("x", "mkdb", user + "x\nx\nCALL mkdb\nnodb ftp\n")):
            self.assertEqual(self.shell(script.replace("%s", password, 1).replace("%s", fail, 1)).stdout, expected, (password, fail))

    def test_names(self):
        long = "a" * 63
        good = {"Shop.Test": "shop.test", "a.b-c.example": "a.b-c.example", "xn--mller-kva.test": "xn--mller-kva.test", "test": "test",
                "a_b.test": "a_b.test", long + ".test": long + ".test", "1.example.org": "1.example.org", "10.0.0.1.example.org": "10.0.0.1.example.org",
                "_dmarc.example.org": "_dmarc.example.org", "123": "123", "4u.test": "4u.test", "a.1": "a.1", "192.168.1.10": "192.168.1.10",
                "0.0.0.0": "0.0.0.0", "1.2": "1.2", "127.example.org": "127.example.org", "127.0.0.1.example.org": "127.0.0.1.example.org", "127": "127"}
        for name, expected in good.items():
            self.assertEqual(self.shell("vhostname=$NAME; site_install_name; echo \"$? $vhostname\"", NAME=name).stdout, "0 %s\n" % expected)
        for name in ("", "-s", "a b", "a/b", "a;b.test", "*.wild.test", "*", ".", "..", ".test", "test.", "a..b", "a.-b.test", "a-.test", "$(id).test",
                     "a'b.test", "a\nb.test", "a" * 64 + ".test", ".".join(["a" * 49] * 6), "_", "127.0.0.1", "127.1", "127.0.0.53"):
            self.assertEqual(self.shell("vhostname=$NAME; site_install_name; echo \"$? $vhostname\"", NAME=name).stdout, "1 %s\n" % name, name)
        # with idn, with python3 only, and with neither
        idn = "idn() { [[ $CHARSET = UTF-8 ]] && sed 's/m\u00fcller/xn--mller-kva/'; }\n"
        none = "".join(name + "() { return 127; }\n" for name in ("idn", "python3", "/usr/libexec/platform-python"))
        no_python = none.replace("idn() { return 127; }\n", "")
        for tools, expected in ((no_python + idn, "shop.xn--mller-kva.test"), ("idn() { return 127; }\n", "shop.xn--mller-kva.test"), (none, "shop.m\u00fcller.test")):
            self.assertEqual(self.shell(tools + "vhostname=$NAME; site_install_name; echo \"$? $vhostname\"", NAME="Shop.m\u00fcller.test").stdout,
                             "0 %s\n" % expected)

    def test_password_without_pwgen(self):
        result = self.shell("pwgen() { return 127; }\nopenssl() { printf '%*s\\n' $(( $3 * 4 / 3 )) '' | tr ' ' R; }\nfor n in 21 27; do site_install_ftppass $n; echo; done")
        lengths = [len(line) for line in result.stdout.splitlines()]
        self.assertTrue(len(lengths) == 2 and min(lengths) >= 16, result.stdout)

    def test_host_is_one_word(self):
        self.assertIn("host=a_b_c_d ", self.shell("vhostname=$'a b\\nc=d'; site_install_line failed none none").stdout)


class Source(unittest.TestCase):
    def test_one_reader_after_each_pipe(self):
        for name, menus, exits in (("centmin.sh", 2, 0), ("centmin-cli.sh", 2, 1), ("tools/nv.sh", 0, 0)):
            source = read(name)
            pipes = re.findall(r"^ +site_install_run (?:funct_nginxaddvhost|wpacctsetup)\n +\} 2>&1 \| tee [^\n]+\n([^\n]*)\n([^\n]*)", source, re.M)
            self.assertEqual(len(pipes), menus + exits + (name == "tools/nv.sh"), name)
            for first, second in pipes:
                self.assertEqual(first.strip(), 'site_install_status "${PIPESTATUS[@]}"')
                self.assertNotIn("PIPESTATUS", second)
            # nothing starts an installer without the wrapper
            for call in re.findall(r"^.*\b(?:funct_nginxaddvhost|wpacctsetup)\b.*$", source, re.M):
                self.assertTrue("site_install_run " in call or call.startswith("funct_nginxaddvhost()"), (name, call))

    def test_every_order_is_checked(self):
        for name, count in (("tools/nv.sh", 4), ("inc/nginx_addvhost.inc", 4), ("inc/wpsetup.inc", 4)):
            orders = [line for line in read(name).splitlines() if re.match(r'^ +"[^"]+/addons/acmetool\.sh" issue ', line)]
            self.assertEqual(len(orders), count, name)
            self.assertTrue(all(line.endswith(" && INSTALL_TLS=ok") for line in orders), name)

    def test_acmetool_switches_before_the_order(self):
        # menu 22 relies on it: a failed led or lelived order leaves only https://
        issue = function(read("addons/acmetool.sh"), "issue_acme")
        self.assertRegex(issue, r"(?s)= 'wptestd' \]\]; then.*?switch_httpsdefault \|\| return 1.*?issue & install letsencrypt ssl")

    def test_certificate_request_files(self):
        # two runs at the same time do not share them
        for name in ("tools/nv.sh", "inc/nginx_addvhost.inc", "inc/wpsetup.inc"):
            body = function(read(name), "sslvhost")
            self.assertEqual(body.count('ssl_tmp=$(mktemp -d "${TMPDIR:-/tmp}/sslvhost.XXXXXX") || return 1\n'), 1, name)
            code = re.sub(r"(?m)^ *#.*", "", body).replace("${TMPDIR:-/tmp}", "")
            self.assertNotIn("/tmp", code, name)
            self.assertEqual(len(re.findall(r'(?:-config|-extfile) "\$ssl_tmp/\w+\.cnf"', code)), 4, name)

    def test_time_limits(self):
        # every nginx -t of a run has one
        for line in read("inc/site_install.inc").splitlines():
            code = line.split("#")[0]
            if "nginx -t" in code and "echo" not in code:
                self.assertRegex(code, r"timeout [0-9]+ nginx -t", line)
        for name in ("tools/nv.sh", "inc/nginx_addvhost.inc"):
            self.assertEqual([line for line in read(name).splitlines() if re.search(r"^[^#]*\bnginx -t\b", line) and "cecho" not in line], [], name)
        # each question to letsdebug.net has one too
        for name, count in (("tools/nv.sh", 2), ("inc/letsdebug.inc", 6)):
            self.assertEqual([line.count("curl -s ${CURL_TIMEOUTS} ") for line in read(name).splitlines() if "https://letsdebug.net" in line], [1] * count, name)
        for name in ("tools/nv.sh", "centmin.sh", "centmin-cli.sh"):
            self.assertRegex(read(name), r"(?m)^CURL_TIMEOUTS=' --max-time [0-9]+ ", name)

    def test_files_before_the_vhost_that_includes_them(self):
        for name in ("tools/nv.sh", "inc/nginx_addvhost.inc", "inc/wpsetup.inc"):
            source = re.sub(r"\$\{?(vhostname)\}?", r"$\1", read(name))
            source = source[source.index("\nsite_install_begin\n"):]
            vhost = source.index('cat > "/usr/local/nginx/conf/conf.d/$vhostname.conf"')
            begin = function(read("inc/site_install.inc"), "site_install_begin")
            self.assertIn(': > "$protect/autoprotect-$vhostname.conf"', begin)
            for path in sorted(set(re.findall(r"(?m)^ *(?:\w+=['\"])?include (/usr/local/nginx/conf/\S*\$vhostname\S*);", source))):
                if "/autoprotect/" in path or "/wpfastcgicache_include_" in path:
                    continue
                written = [source.find(form + path) for form in ('cat > "', 'touch "', '" "') if form + path in source]
                first = vhost if ".crt.key.conf" not in path else source.index('cat > "/usr/local/nginx/conf/conf.d/$vhostname.ssl.conf"<<ESX')
                self.assertTrue(written and min(written) < first, (name, path))

    def test_temporary_log_is_gone(self):
        uses = [line.strip() for line in read("inc/wpsetup.inc").splitlines() if "/tmp/setupwp.log" in line]
        self.assertEqual(uses, ["if [ -f /tmp/setupwp.log ]; then", "rm -rf /tmp/setupwp.log"])

    def test_wpcache_way_back(self):
        # wpcache migrate failed, and putting the old state back worked or failed too
        source = read("inc/wpsetup.inc")
        script = "\n".join([re.search(r"(?m)^wpcache_fail\(\) .*$", source).group(), function(source, "wpcache_undo"),
                            "wpcache_rollback() { echo \"rollback $1\"; return $RC; }", "wpc_domain=%s wpc_bak=/backup" % HOST,
                            "wpcache_undo 'the update failed'; echo \"code $?\""])
        for rc, told in ((0, "nothing was migrated: %s is back on its previous Cache Enabler setup" % HOST),
                         (1, "%s was not migrated, and it is not fully back on its previous setup. Fix the errors above, then run: "
                             "centmin-cli.sh wpcache restore %s /backup" % (HOST, HOST))):
            out = subprocess.run([BASH, "-c", script], env=dict(os.environ, RC=str(rc)), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 encoding="utf-8", timeout=20).stdout
            self.assertEqual(out, "wpcache error: the update failed\nrollback /backup\nwpcache error: %s\ncode 1\n" % told)


class Startup(Case):
    """Functions of inc/cpcheck.inc, which centmin.sh runs each time it starts."""

    def update(self, second):
        """Two vhosts with an old value. The second nginx -t runs the given commands first."""
        self.fresh()
        for name in "ab":
            self.box.put("usr/local/nginx/conf/conf.d/%s.conf" % name, "server {\n  ssl_buffer_size 4k;\n}\n")
        root = str(self.box.root)
        (self.box.root / "usr/bin/cmp").symlink_to(shutil.which("cmp"))
        self.box.script("usr/local/sbin/nginx", "#!%s\necho >> %s/tests\n[ $(wc -l < %s/tests) != 2 ] || { cd %s/usr/local/nginx/conf/conf.d; %s; }\n"
                        % (BASH, root, root, root, second))
        self.box.put(CMM[1:] + "/update.sh", "NGINX_ALLOWOVERRIDE=y CENTMINLOGDIR=%s%s\n" % (root, LOGS)
                     + self.box.moved(function(read("inc/cpcheck.inc"), "update_nginx_sslbuffer")) + "update_nginx_sslbuffer\n")
        run = self.box.run("update.sh")
        self.assertEqual((run.code, (self.box.root / "tests").read_text().count("\n")), (0, 2), run.out)
        return run, ["".join((self.box.root / "usr/local/nginx/conf/conf.d" / (name + ".conf")).read_text().split()) for name in "ab"]

    def test_ssl_buffer_size(self):
        old, new = "server{ssl_buffer_size4k;}", "server{ssl_buffer_size16k;}"
        self.assertEqual(self.update("true")[1], [new, new])
        run, files = self.update("false")
        self.assertEqual(files, [old, old], run.out)
        self.assertNotIn("changed meanwhile", run.out)
        self.assertIn("vhosts restored (copies in ", run.out)
        # another command wrote to one of the files in between
        run, files = self.update("echo '# mine' >> a.conf; false")
        self.assertEqual(files, [new + "#mine", old], run.out)
        self.assertRegex(run.out, r"(?m)^not restored, because it was changed meanwhile: \S+/a\.conf$")
        self.assertNotRegex(run.out, r"changed meanwhile: \S+/b\.conf")
        self.assertIn("vhosts restored except those named above (copies in ", run.out)

    def test_ssl_buffer_size_at_the_same_second(self):
        # two starts of centmin.sh: each has its own copies. The date of this server stands still
        self.update("false")
        (self.box.root / "tests").unlink()
        self.assertEqual(self.box.run("update.sh").code, 0)
        folders = list((self.box.root / LOGS[1:]).glob("sslbuffer-update-*"))
        self.assertEqual([sorted(path.name for path in folder.iterdir()) for folder in folders], [["a.conf", "b.conf"]] * 2)

    def start(self, *names, **env):
        """Run these functions as one start does, and return the services that it restarted."""
        # up to the empty line: two of them write a file with a } of its own
        source = "".join(re.search(r"^%s\(\) \{.*?^\}\n(?=\n)" % name, read("inc/cpcheck.inc"), re.M | re.S).group() for name in names)
        root = str(self.box.root)
        for path in ("/usr/local/nginx/", "/usr/local/src/", "/etc/crontab", "/etc/profile", "/etc/init.d/", LOGS + "/", "/tmp/phprestart-check"):
            source = source.replace(path, root + path).replace(path.replace("/", r"\/"), (root + path).replace("/", r"\/"))
        self.box.put("restarts", "")
        self.box.put(CMM[1:] + "/start.sh", "cmservice() { echo \"$*\" >> %s/restarts; }\ncmservice_if_enabled() { cmservice \"$@\"; }\n%s%s\n"
                     % (root, source, "\n".join(names)))
        return self.box.run("start.sh", **env), (self.box.root / "restarts").read_text().splitlines()

    def test_path_in_crontab(self):
        # added once to /etc/crontab, and a line that has it already stays as it is
        self.box.put("etc/profile", "\n")
        stock, one, job = "PATH=/sbin:/bin:/usr/sbin:/usr/bin", ":/usr/local/bin", "MAILTO=root\n1 1 29 2 * root /usr/local/bin/my-job\n"
        for before, after in ((stock, stock + one), (stock + one, stock + one), (stock + one * 3, stock + one * 3), (" " + stock, " " + stock + one),
                              (stock + ":/opt/x", stock + one + ":/opt/x"), (stock + one + "\n" + stock, stock + one + "\n" + stock + one),
                              ("PATH=/usr/bin:/bin", "PATH=/usr/bin:/bin"), ("# " + stock, "# " + stock)):
            for rest in ("MAILTO=root\n", job):
                with self.subTest(before=before, rest=rest):
                    self.box.put("etc/crontab", before + "\n" + rest)
                    done = [self.start("cronpathadjust") for _ in range(3)]
                    self.assertEqual("".join(run.out for run, _ in done), "")
                    self.assertEqual((self.box.root / "etc/crontab").read_text(), after + "\n" + rest)
                    # crond restarts only for a changed line
                    self.assertEqual(sum((services for _, services in done), []), ["crond restart"] * (before != after))

    def test_flush(self):
        # both scripts flush the files that a start changed, after the last step that changes one and before the first command
        for name in ("centmin.sh", "centmin-cli.sh"):
            lines = read(name).splitlines()
            at = lines.index("flush_start_changes")
            self.assertEqual(lines.count("flush_start_changes"), 1)
            self.assertGreater(at, max(n for n, line in enumerate(lines) if re.match(r"  (cpcheck|dos2unix|  dos2unix|checkipvsix)\b", line) and n < lines.index("# FUNCTIONS")))
            self.assertLess(at, lines.index("# FUNCTIONS"))
        root = self.box.root
        script = "INITIALINSTALL=%s\n" + function(read("inc/cpcheck.inc"), "flush_start_changes") + "flush_start_changes\necho \"code $?\"\nwait\n"
        warning = "Warning: this server is still writing changed files to its disk. Do not power it off now\n"
        # a disk that hangs: sync ignores signals, and does not end before this test directory is gone
        hang = "trap '' TERM INT HUP PIPE; while [ -d %s/proc ]; do /bin/sleep .1; done" % root
        for install, body, out, calls, limit in (("n", "", "code 0\n", 1, 5), ("y", "", "code 0\n", 0, 5), ("n", hang, warning + "code 0\n", 1, 14)):
            with self.subTest(install=install, body=body):
                self.box.put("synced", "")
                self.box.script("usr/bin/sync", "#!%s\necho sync >> %s/synced\n%s\n" % (BASH, root, body))
                self.box.put(CMM[1:] + "/start.sh", script % install)
                begin = time.time()
                run = self.box.run("start.sh")
                self.assertEqual((run.code, run.out), (0, out))
                self.assertEqual((root / "synced").read_text(), "sync\n" * calls)
                self.assertLess(time.time() - begin, limit)

    def test_missing_nginx_conf(self):
        # a rollback that was cut off leaves no nginx.conf: a restart would stop the nginx that still runs
        conf, names = self.box.root / "usr/local/nginx/conf", ("dft_phpupstream", "update_webp_inc", "normalize_accept_encoding")
        self.box.put("usr/local/src/centminmod/config/nginx/webp.conf", "# webpok\n")
        for webp in (None, "# old\n", "# webpok\n"):
            with self.subTest(webp=webp):
                shutil.rmtree(str(conf))
                conf.mkdir()
                if webp:
                    self.box.put("usr/local/nginx/conf/webp.conf", webp)
                run, services = self.start(*names)
                self.assertEqual((run.code, run.out, services), (0, "", []))
                self.assertFalse((conf / "nginx.conf").exists())
                # with nginx.conf each include is added once
                self.box.put("usr/local/nginx/conf/nginx.conf", "include %s/fastcgi_param_https_map.conf;\ninclude %s/geoip.conf;\n" % (conf, conf))
                run, services = self.start(*names)
                self.assertEqual((run.code, services), (0, ["nginx restart"] * (4 if webp == "# old\n" else 3)), run.out)
                text = (conf / "nginx.conf").read_text()
                self.assertEqual([text.count("include %s/%s;" % (conf, name)) for name in ("default_phpupstream.conf", "webp.conf", "normalize_encoding.conf")], [1, 1, 1], text)
                self.assertEqual((conf / "webp.conf").read_text(), "# webpok\n")
                self.assertTrue((conf / "default_phpupstream.conf").is_file())
                self.assertEqual(self.start(*names)[1], [])
                self.assertEqual((conf / "nginx.conf").read_text(), text)

    def test_missing_nginx_conf_other_files(self):
        # these change another file than nginx.conf, and restart nginx for it. The change waits for nginx.conf too
        nginx, https = ["nginx restart"], "fastcgi_param  HTTPS              $https if_not_empty;\n"
        for name, path, before, after, restarts, again in (
                ("ngx_brotlibuffersfix", "usr/local/nginx/conf/brotli_inc.conf", "brotli_buffers 32 8k;\n", "brotli_buffers 1024 8k;\n", nginx, []),
                ("ngxmaster_openfiles", "etc/init.d/nginx", "#!/bin/sh\n", "#!/bin/sh\nulimit -n 524288\n\n", nginx, []),
                ("fixphpfpm_httpproxy", "usr/local/nginx/conf/php.conf", https, https + 'fastcgi_param  HTTP_PROXY         "";\n', nginx + ["php-fpm restart"], []),
                # restarts nginx at each start, that is not new. Its change does not wait
                ("opt_sslcache", "usr/local/nginx/conf/ssl_include.conf", "shared:SSL:10m;\n", None, nginx, nginx)):
            with self.subTest(name=name):
                env = dict(CENTOS_SEVEN="7", NGINX_SSLCACHE_ALLOWOVERRIDE="y")
                conf, file = self.box.root / "usr/local/nginx/conf/nginx.conf", self.box.root / path
                conf.unlink()
                self.box.put(path, before)
                run, services = self.start(name, **env)
                self.assertEqual((run.code, services), (0, []), run.out)
                if after:
                    self.assertEqual(file.read_text(), before)
                self.box.put("usr/local/nginx/conf/nginx.conf", "http {\n}\n")
                for expected in (restarts, again):
                    run, services = self.start(name, **env)
                    self.assertEqual((run.code, services), (0, expected), run.out)
                    if after:
                        self.assertEqual(file.read_text(), after)


class ControlC(Case):
    """Ctrl+C reaches every process of the group. The run cleans up, and the script that called it stops."""

    def loop(self, command, **env):
        self.box.script(CMM[1:] + "/loop.sh", 'for d in one two; do echo "NEXT $d"; "$BASH" %s%s/%s; echo "RC $?"; done\necho SCRIPT_END\n'
                        % (self.box.root, CMM, command))
        run = self.box.run("loop.sh", STUB_SIGNAL="INT", **env)
        self.assertEqual(run.code, -signal.SIGINT, run.out[-2000:])
        self.assertEqual((run.out.count("NEXT"), "SCRIPT_END" in run.out), (1, False), run.out[-2000:])
        folder = self.box.root / "home/nginx/domains/one.example.org"
        self.assertTrue((folder / ".site_install").is_file())
        return sorted(p.name for p in (self.box.root / "usr/local/nginx/conf/conf.d").glob("one*"))

    def test_nv(self):
        for env in (dict(STUB_KILL="openssl req*"), dict(STUB_KILL="service nginx restart"), dict(STUB_ACME="kill")):
            with self.subTest(env=env):
                self.fresh()
                self.loop("tools/nv.sh -d $d.example.org -s lelive", **env)
        self.fresh()
        names = self.loop("tools/nv.sh -d $d.example.org -s y", STUB_KILL="service nginx restart", STUB_BAD_LATE="one*.conf")
        self.assertEqual(names, ["one.example.org.conf.failed", "one.example.org.ssl.conf.failed"])

    def test_nvwp(self):
        for when in ("mariadb-admin create*", "wp core install*", "systemctl restart php-fpm*"):
            with self.subTest(when=when):
                self.fresh()
                self.loop("tools/nvwp.sh -d $d.example.org -e a@example.org", STUB_KILL=when)

    def test_addvhost(self):
        for name in ("centmin.sh", "centmin-cli.sh"):
            with self.subTest(name=name):
                self.fresh()
                self.loop(name + " addvhost <<< $'y\\n'$d$'.example.org\\ny\\nn\\n'", STUB_KILL="nginx -V")

    def test_terminal(self):
        # tee is gone too, and the result and the commands still show on the terminal
        script = str(self.box.root) + CMM + "/tools/nv.sh"
        env = {"HOME": str(self.box.root) + "/root", "TMPDIR": str(self.box.root) + "/tmp", "LC_ALL": "C", "TERM": "xterm",
               "STUB_KILL": "service nginx restart", "STUB_SIGNAL": "INT"}
        try:
            pid, terminal = pty.fork()
        except OSError as error:
            self.skipTest(str(error))
        if pid == 0:
            os.execve(BASH, [BASH, script, "-d", HOST, "-s", "y"], env)
        out = b""
        while True:
            try:
                data = os.read(terminal, 65536)
            except OSError:
                break
            if not data:
                break
            out += data
        status = os.waitpid(pid, 0)[1]
        os.close(terminal)
        text = out.decode("utf-8", "replace")
        self.assertTrue(os.WIFSIGNALED(status) and os.WTERMSIG(status) == signal.SIGINT, (status, text[-1500:]))
        self.assertEqual(RESULT.findall(text.replace("\r", "")), [(HOST, "failed", "none", "none")], text[-1500:])
        self.assertIn("Commands to remove what is left of " + HOST, text)


class EndOfInput(Case):
    """A question that repeats, and the main menu, stop when standard input ends."""

    def test_main_menu(self):
        for name in ("centmin.sh", "centmin-cli.sh"):
            source = read(name)
            end = source.index('        case "$option" in\n', source.index('read -ep "Enter option [ 1 - 24 ] " option\n'))
            loop = source[source.rindex("            while :\n", 0, end):end]
            self.assertIn("23). Update Centmin Mod Code Base", loop)
            self.box.script(CMM[1:] + "/loop.sh", "cecho() { echo \"$1\"; }\n" + self.box.moved(loop)
                            + 'echo "GOT=[$option]"\n[[ "$option" != 24 ]] || exit 0\ndone\n')
            for stdin, code, got in (("", 1, []), ("5\n", 1, ["5"]), ("\n5\n\n", 1, ["", "5", ""]), ("24\n", 0, ["24"]), ("5\n24", 0, ["5", "24"])):
                with self.subTest(name=name, stdin=stdin):
                    run = self.box.run("loop.sh", stdin=stdin, limit=100000)
                    self.assertEqual((run.code, re.findall(r"GOT=\[(.*)\]", run.out)), (code, got), run.out[-600:])
                    self.assertEqual(run.out.count("no more input, leaving the menu"), code)
                    self.assertEqual(run.out.count("24). Exit"), len(got) + code)

    def test_questions(self):
        menu2, wp = ("centmin-cli.sh", "addvhost"), ("centmin-cli.sh", "addwpvhost")
        start = "y\n" + HOST + "\nn\nn\n"
        for entry, stdin, text in (
                (menu2, start + "ftpuser\nn\nweak\n", "password strength not strong enough"), (menu2, start + "ftpuser\nn\nweak\nweak2", "password strength"),
                (menu2, start + "ftpuser\nn\n", "password strength"), (wp, "y\na/b\n", "subdirectory is not supported"),
                (wp, start + "n\ny\ny\ny\nn\nn\ny\nn\nboss\nweak\n", "password strength"),
                (wp, start + "n\ny\ny\ny\nn\nn\nn\nn\nnot-an-address\n1\n", "make sure email address is valid"),
                (wp, start + "n\ny\ny\ny\nn\nn\nn\nn\na@example.org\n1\nftpuser\nn\nweak\n", "password strength")):
            with self.subTest(entry=entry, stdin=stdin):
                self.fresh(PUREFTPD_DISABLED="n")
                before = self.box.tree()
                run = self.box.run(*entry, stdin=stdin, limit=100000)
                self.assertEqual((run.code, [line[1:] for line in run.results]), (2, [("failed", "none", "none")]), run.out[-1500:])
                self.assertIn("no more input, and the last answer was not accepted", run.out)
                self.assertLessEqual(run.out.count(text), 2)
                self.assertEqual(self.box.tree(), before)


class Nv(Case):
    def test_modes(self):
        for args, tls in (((), "none"), (("-s", "n"), "none"), (("-s", ""), "none"), (("-s", "y"), "ok"), (("-s", "yd"), "ok"),
                          (("-s", "ydle"), "ok"), (("-s", "Y"), "ok"), *((("-s", mode), "ok") for mode in ORDERS)):
            with self.subTest(args=args):
                self.fresh()
                run = self.expect(self.box.nv("-d", HOST, *args), 0, tls=tls)
                order = "acmetool issue " + HOST + (" " + ORDERS[args[1]]).rstrip() if args and args[1] in ORDERS else ""
                self.assertEqual([c for c in run.calls.splitlines() if c.startswith("acmetool")], [order] if order else [])
                self.assertIn("vhost for %s created successfully" % HOST, run.out)
                self.assertIn("vhost for %s setup successfully" % HOST, run.out)
                self.assertEqual(run.calls.splitlines().count("service nginx restart"), 1)

    def test_vhost_files_in_the_text(self):
        # yd removes the http vhost file and ydle keeps it
        for mode, files in (("n", (".conf",)), ("y", (".conf", ".ssl.conf")), ("ydle", (".conf", ".ssl.conf")), ("yd", (".ssl.conf",))):
            with self.subTest(mode=mode):
                self.fresh()
                run = self.expect(self.box.nv("-d", HOST, "-s", mode), 0, tls="none" if mode == "n" else "ok")
                conf = self.box.root / "usr/local/nginx/conf/conf.d"
                self.assertEqual(sorted(f.name for f in conf.glob(HOST + "*")), [HOST + end for end in files])
                http = ".conf" in files
                self.assertEqual("domain: http://" + HOST in run.out, http)
                self.assertEqual("vhost conf file for %s created: %s/%s.conf\n" % (HOST, conf, HOST) in run.out, http)
                self.assertEqual(" rm -rf %s/%s.conf\n" % (conf, HOST) in run.out, http)
                self.assertIn(" rm -rf %s/%s.ssl.conf\n" % (conf, HOST), run.out)

    def test_failed_order(self):
        for mode, arg in ORDERS.items():
            for how in ("late", "early"):
                with self.subTest(mode=mode, how=how):
                    self.fresh()
                    run = self.expect(self.box.nv("-d", HOST, "-s", mode, STUB_ACME=how), 75, tls="failed")
                    self.assertIn("vhost ssl for %s FAILED: the Letsencrypt SSL certificate order failed" % HOST, run.out)
                    self.assertRegex(run.out, r"until this command works:\n\S+/addons/acmetool\.sh issue %s%s\n" % (HOST, " " + arg if arg else ""))
                    self.assertIn("vhost for %s created successfully" % HOST, run.out)
                    self.assertIn("do not add the site again", run.out)

    def test_letsencrypt_not_enabled(self):
        for mode in ORDERS:
            with self.subTest(mode=mode):
                self.fresh(LETSENCRYPT_DETECT="n")
                run = self.expect(self.box.nv("-d", HOST, "-s", mode), 75, tls="failed")
                self.assertIn("LETSENCRYPT_DETECT='y' is not set", run.out)
                self.assertNotIn("acmetool", run.calls)
        self.fresh()
        (self.box.root / (CMM[1:] + "/addons/acmetool.sh")).unlink()
        self.assertIn("acmetool.sh is missing", self.expect(self.box.nv("-d", HOST, "-s", "le"), 75, tls="failed").out)

    def test_existing_site(self):
        self.box.config(LETSENCRYPT_DETECT="y", PUREFTPD_DISABLED="y")
        self.box.put("home/nginx/domains/%s/public/index.php" % HOST, "mine\n")
        before = self.box.tree()
        for extra in ((), ("-u", "ftpuser")):
            for installed in (True, False):
                if not installed:
                    (self.box.root / "usr/bin/pure-pw").unlink()
                run = self.expect(self.box.nv("-d", HOST, "-s", "lelive", *extra), 1, site="failed")
                self.assertIn("vhost for %s already exists" % HOST, run.out)
                self.assertNotIn("FTP password", run.out)
                self.assertNotIn(SECRETS[2], run.out)
                self.assertNotRegex(run.calls, r"(?m)^(acmetool|pure-pw|pwgen|yum|service|curl -[^V]|openssl)")
                self.assertEqual(self.box.tree(), before)
                if not installed:
                    (self.box.root / "usr/bin/pure-pw").symlink_to(self.box.root / "usr/bin/_stub")

    def test_main_hostname(self):
        before = self.box.tree()
        run = self.expect(self.box.nv("-d", MAINHOST, "-s", "y", "-u", "ftpuser"), 1, site="failed", host=MAINHOST)
        self.assertNotIn("FTP password", run.out)
        self.assertEqual(self.box.tree(), before)

    def test_invalid_request(self):
        before = self.box.tree()
        for args, host in (((), "none"), (("-s", "y"), "none"), (("-d",), "none"), (("-d", ""), "none"), (("-d", "a b", "-s", "y"), "a_b"),
                           (("-d", "a/b", "-s", "y"), "a_b"), (("-d", HOST, "-s", "bogus"), HOST), (("-d", HOST, "-s", "live"), HOST),
                           (("-d", HOST, "-s", "Lelive"), HOST), (("-d", HOST, "-x"), HOST), (("-u", "ftpuser"), "none"),
                           (("-d", "-s", "y"), "-s"), (("-d", "*.wild.test", "-s", "y"), "_.wild.test"), (("-d", "a;b.test", "-s", "n"), "a_b.test"),
                           (("-d", "_", "-s", "n"), "_"), (("-d", "127.0.0.1", "-s", "n"), "127.0.0.1"), (("help",), "none")):
            with self.subTest(args=args):
                run = self.expect(self.box.nv(*args), 2, site="failed", host=host)
                self.assertIn("Usage:", run.out)
                self.assertNotRegex(run.calls, r"(?m)^(acmetool|pure-pw|pwgen|service|openssl)")
                self.assertEqual(self.box.tree(), before)

    def test_word_without_an_option(self):
        # what follows such a word was never read: nv -d domain extra -s y made a site without HTTPS
        before = self.box.tree()
        for args, left in ((("extra", "-s", "y"), "extra -s y"), (("-s", "y", "extra"), "extra"), (("", "-s", "y"), " -s y"), (("--", "-s", "y"), "-s y")):
            with self.subTest(args=args):
                run = self.expect(self.box.nv("-d", HOST, *args), 2, site="failed")
                self.assertIn("Error: nv does not know what to do with: %s\n" % left, run.out)
                self.assertEqual(self.box.tree(), before)
        # empty words at the end hide nothing, for example "$user" "$password" in a script
        for words in (("",), ("", ""), (" ",), ("\t", "")):
            with self.subTest(words=words):
                self.fresh()
                self.expect(self.box.nv("-d", HOST, "-s", "y", *words), 0, tls="ok")

    def test_site_of_a_local_network(self):
        self.expect(self.box.nv("-d", "192.168.1.10", "-s", "n"), 0, host="192.168.1.10")

    def test_broken_before(self):
        # another site's vhost breaks nginx -t: nothing is built
        for args in (("-s", "n"), ("-s", "lelive", "-u", "ftpuser")):
            with self.subTest(args=args):
                before = self.box.tree()
                run = self.expect(self.box.nv("-d", HOST, *args, STUB_FAIL="nginx -t"), 1, site="failed")
                self.assertIn("nginx -t fails already, before anything was changed for " + HOST, run.out)
                self.assertNotIn("FTP password", run.out)
                self.assertNotRegex(run.calls, r"(?m)^(acmetool|pure-pw|pwgen|service|openssl)")
                self.assertEqual(self.box.tree(), before)

    def test_nginx_failure(self):
        for ssl, tls in (("n", "none"), ("y", "failed"), ("lelive", "failed")):
            with self.subTest(ssl=ssl):
                self.fresh()
                older = self.box.put("usr/local/nginx/conf/conf.d/%s.conf.failed" % HOST, "older\n")
                run = self.expect(self.box.nv("-d", HOST, "-s", ssl, "-u", "ftpuser", STUB_BAD=HOST + "*.conf"), 1, site="failed", tls=tls)
                # a restart with this configuration would stop every other site
                self.assertNotIn("service nginx restart", run.calls)
                self.assertNotIn("acmetool", run.calls)
                self.set_aside(run, [".conf.failed.1"] + ([] if ssl == "n" else [".ssl.conf.failed"]))
                self.assertEqual(older.read_text(), "older\n")
                self.assertIn("nginx -t passes again and nginx runs without " + HOST, run.out)
                self.assertIn(" pure-pw userdel ftpuser && pure-pw mkdb\n", run.out)

    def test_reload_failure(self):
        # the new vhost is moved aside, and nginx can not be reloaded, for example because it does not run
        run = self.box.nv("-d", HOST, "-s", "n", STUB_BAD=HOST + "*.conf", STUB_FAIL="service nginx reload")
        self.expect(run, 1, site="failed")
        self.assertIn("service nginx reload\n", run.calls)
        self.assertIn("nginx -t passes again without %s, but nginx could not be reloaded" % HOST, run.out)
        for text in ("nginx runs without", "not affected"):
            self.assertNotIn(text, run.out)
        self.set_aside(run, [".conf.failed"])

    def test_neighbour_half_written(self):
        # another run is writing its vhost: nginx -t fails for a moment, before the build or after it
        for when in ("1-3@nginx -t", "2-4@nginx -t", "3-6@nginx -t", "4-7@nginx -t"):
            with self.subTest(when=when):
                self.fresh()
                self.expect(self.box.nv("-d", HOST, "-s", "y", STUB_FAIL=when), 0, tls="ok")

    def test_another_file_is_the_cause(self):
        conf = self.box.root / "usr/local/nginx/conf/conf.d"
        # during the certificate order: the site works, stays where it is and keeps its files
        run = self.expect(self.box.nv("-d", HOST, "-s", "lelive", STUB_FAIL="4@nginx -t"), 75, tls="ok")
        self.assertEqual(sorted(p.name for p in conf.glob(HOST + "*")), [HOST + ".conf", HOST + ".ssl.conf"])
        self.assertIn('unknown directive "oops" in %s/other.test.conf:7' % conf, run.out)
        self.assertNotIn("conflicting server name", run.out.split("nginx fails without")[1])
        self.assertNotIn("Commands to remove what is left", run.out)
        self.assertFalse((self.box.root / "home/nginx/domains" / HOST / ".site_install").exists())
        # before the first restart: built, and not loaded yet
        self.fresh()
        run = self.box.nv("-d", HOST, "-s", "y", STUB_FAIL="3@nginx -t")
        self.assertEqual((run.code, run.results), (1, [(HOST, "failed", "none", "failed")]), run.out[-2000:])
        self.assertIn("After that, load %s with: nginx -t && service nginx reload" % HOST, run.out)
        self.assertEqual(len(list((self.box.root / "usr/local/nginx/conf/conf.d").glob(HOST + "*.conf"))), 2)
        self.assertNotIn("Commands to remove what is left", run.out)
        # both are wrong: this run's own files go
        self.fresh()
        run = self.box.nv("-d", HOST, "-s", "y", STUB_FAIL="3@nginx -t", STUB_BAD=HOST + "*.conf")
        self.assertEqual((run.code, run.results), (1, [(HOST, "failed", "none", "failed")]), run.out[-2000:])
        self.set_aside(run, [".conf.failed", ".ssl.conf.failed"])
        self.assertIn("nginx -t still fails because of another file", run.out)

    def test_nginx_test_hangs(self):
        run = self.expect(self.box.nv("-d", HOST, "-s", "y", STUB_HANG="1"), 1, site="failed")
        self.assertIn("nginx -t did not finish in 20 seconds", run.out)
        self.assertEqual((self.box.root / "hangs").read_text().count("\n"), 1)
        self.fresh()
        run = self.expect(self.box.nv("-d", HOST, "-s", "y", STUB_HANG="4"), 75, tls="ok")
        self.assertIn("nginx -t did not finish in 10 seconds. The vhost files of %s are in place" % HOST, run.out)
        # once at the end of the run and once in the recovery, which moves nothing then
        self.assertEqual((self.box.root / "hangs").read_text().count("\n"), 2)
        self.assertTrue((self.box.root / "usr/local/nginx/conf/conf.d" / (HOST + ".conf")).is_file())

    def test_same_name_twice(self):
        # the other run makes the folder after this one has looked
        run = self.expect(self.box.nv("-d", HOST, "-s", "y", "-u", "ftpuser", STUB_CLAIM=HOST), 1, site="failed")
        self.assertIn("Another run is adding %s at this moment, process 4711" % HOST, run.out)
        self.assertNotIn("rm -rf", run.out)
        self.assertNotIn("pure-pw useradd", run.calls)
        folder = self.box.root / "home/nginx/domains" / HOST
        self.assertEqual([p.name for p in folder.iterdir()], [".site_install"])
        # that run was killed
        (self.box.root / "proc/4711/cmdline").unlink()
        run = self.expect(self.box.nv("-d", HOST), 1, site="failed")
        self.assertIn("An earlier run ended before %s was finished, started 2026-12-24 01:02:03." % HOST, run.out)
        self.assertIn(" rm -rf %s\n" % folder, run.out)
        # killed right after it made the folder
        (folder / ".site_install").unlink()
        run = self.expect(self.box.nv("-d", HOST), 1, site="failed")
        self.assertIn("The folder is empty and has no vhost", run.out)
        self.assertIn(" rmdir %s\n" % folder, run.out)
        self.assertNotIn("rm -rf", run.out)
        # an empty folder with a vhost is a site
        self.box.put("usr/local/nginx/conf/conf.d/%s.conf" % HOST, "mine\n")
        self.assertNotIn("rmdir", self.expect(self.box.nv("-d", HOST), 1, site="failed").out)
        (self.box.root / "usr/local/nginx/conf/conf.d" / (HOST + ".conf")).unlink()
        folder.rmdir()
        self.expect(self.box.nv("-d", HOST), 0)
        self.assertEqual(stat.S_IMODE(folder.stat().st_mode) & 0o777, 0o750)

    def test_two_real_runs(self):
        if Path("/proc/self/cmdline").exists():
            shutil.rmtree(str(self.box.root / "proc"))
            (self.box.root / "proc").symlink_to("/proc")
        for number in range(4):
            name = "d%d.example.org" % number
            env = {"PATH": "", "HOME": str(self.box.root) + "/root", "TMPDIR": str(self.box.root) + "/tmp", "LC_ALL": "C", "TERM": "xterm"}
            runs = [subprocess.Popen([BASH, str(self.box.root) + CMM + "/tools/nv.sh", "-d", name, "-s", "y"], env=env, stdin=subprocess.DEVNULL,
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT) for _ in range(2)]
            outs = [run.communicate(timeout=60)[0].decode("utf-8", "replace") for run in runs]
            self.assertEqual(sorted(run.returncode for run in runs), [0, 1], outs)
            loser = outs[0] if runs[0].returncode else outs[1]
            if (self.box.root / "proc").is_symlink():
                self.assertNotIn("Commands to remove what is left", loser)
            conf = self.box.root / "usr/local/nginx/conf/conf.d"
            self.assertEqual(sorted(p.name for p in conf.glob(name + "*")), [name + ".conf", name + ".ssl.conf"])

    def test_killed(self):
        # kill -9: no clean-up at all, so the next run has to say it
        self.box.nv("-d", HOST, "-s", "y", STUB_KILL="openssl req*", STUB_KILL_WITH="KILL")
        run = self.expect(self.box.nv("-d", HOST, "-s", "y"), 1, site="failed")
        self.assertIn("An earlier run ended before %s was finished" % HOST, run.out)
        commands = re.findall(r"(?m)^ (rm -rf \S+)$", run.out)
        subprocess.run([BASH, "-e"], input="\n".join(commands), universal_newlines=True, check=True, env={"PATH": str(self.box.root / "usr/bin")})
        self.expect(self.box.nv("-d", HOST, "-s", "y"), 0, tls="ok")

    def test_name_that_ends_in_ssl(self):
        self.expect(self.box.nv("-d", "real.test", "-s", "y"), 0, tls="ok", host="real.test")
        before = self.box.tree()
        run = self.expect(self.box.nv("-d", "real.test.ssl", "-s", "n"), 1, site="failed", host="real.test.ssl")
        self.assertIn("real.test.ssl.conf already exists", run.out)
        self.assertEqual(self.box.tree(), before)

    def test_restart_failure(self):
        # another program has port 443: nginx is down until the new vhost files are gone
        run = self.expect(self.box.nv("-d", HOST, "-s", "lelive", STUB_PORT=HOST + "*.conf"), 1, site="failed", tls="failed")
        self.assertNotIn("acmetool", run.calls)
        self.set_aside(run, [".conf.failed", ".ssl.conf.failed"])
        self.assertEqual(re.findall(r"(?m)^service nginx (?:re)?start$", run.calls),
                         ["service nginx restart", "service nginx start", "service nginx start", "service nginx start"])
        self.assertIn("nginx runs without " + HOST, run.out)
        # systemd refused one more restart in a short time
        self.fresh()
        run = self.expect(self.box.nv("-d", HOST, "-s", "n", STUB_FAIL="service nginx restart"), 0)
        self.assertIn("systemctl reset-failed nginx\nservice nginx start\n", run.calls)
        self.fresh()
        run = self.expect(self.box.nv("-d", HOST, "-s", "n", STUB_FAIL="service nginx *start"), 1, site="failed")
        self.assertIn("nginx fails without %s too" % HOST, run.out)
        self.assertIn("nginx does not start, see systemctl status nginx", run.out)
        self.assertTrue((self.box.root / "usr/local/nginx/conf/conf.d" / (HOST + ".conf")).is_file())

    def test_later_failure(self):
        # calls of nginx -t: two before the build, one after it, then the include changes, then the last look
        for config, fail in ((dict(VHOSTCTRL_CLOUDFLAREINC="y"), "4@nginx -t"), (dict(VHOSTCTRL_CLOUDFLAREINC="y"), "service nginx reload"),
                             (dict(VHOSTCTRL_AUTOPROTECTINC="n"), "4@nginx -t"), ({}, "4@nginx -t")):
            with self.subTest(config=config, fail=fail):
                self.fresh(**config)
                run = self.box.nv("-d", HOST, "-s", "n", STUB_FAIL=fail)
                # with nothing else wrong the site itself is fine
                code, site = (1, "failed") if config else (75, "ok")
                self.assertEqual((run.code, run.results), (code, [(HOST, site, "none", "none")]), run.out[-2000:])
                self.assertEqual("nginx fails without %s too" % HOST in run.out, "-t" in fail)
                self.assertTrue((self.box.root / "usr/local/nginx/conf/conf.d" / (HOST + ".conf")).is_file())
                self.assertNotIn("Commands to remove what is left", run.out)

    def test_who_has_the_name(self):
        # capitals, a vhost without a folder, and a site made by an older version with capitals
        for there, asked in (("home/nginx/domains/shop.test/public/x", "Shop.Test"), ("usr/local/nginx/conf/conf.d/shop.test.conf", "shop.test"),
                             ("usr/local/nginx/conf/conf.d/shop.test.ssl.conf", "SHOP.test"), ("usr/local/nginx/conf/conf.d/Shop.test.conf", "shop.test"),
                             ("home/nginx/domains/Shop.Test/x", "shop.test")):
            with self.subTest(there=there):
                self.fresh()
                self.box.put(there, "mine\n")
                before = self.box.tree()
                run = self.expect(self.box.nv("-d", asked, "-s", "y", "-u", "ftpuser"), 1, site="failed", host="shop.test")
                self.assertIn("already exists", run.out)
                self.assertNotIn("rm -rf", run.out)
                self.assertEqual(self.box.tree(), before)
        # a site that works never gets removal commands, also when an older .failed file is beside it
        self.fresh()
        for end in (".conf", ".conf.failed"):
            self.box.put("usr/local/nginx/conf/conf.d/shop.test" + end, "mine\n")
        self.assertNotIn("rm -rf", self.expect(self.box.nv("-d", "shop.test"), 1, site="failed", host="shop.test").out)
        self.fresh()
        self.box.put("usr/local/nginx/conf/conf.d/virtual.conf", "server_name " + MAINHOST.title() + ";\n")
        self.expect(self.box.nv("-d", MAINHOST.upper(), "-s", "y"), 1, site="failed", host=MAINHOST)
        self.fresh()
        self.expect(self.box.nv("-d", "New.Example.ORG", "-s", "y"), 0, tls="ok", host="new.example.org")
        self.assertTrue((self.box.root / "home/nginx/domains/new.example.org/public/index.html").is_file())
        self.fresh()
        self.expect(self.box.nv("-d", "b\u00fccher.example", "-s", "y"), 0, tls="ok", host="xn--bcher-kva.example")

    def test_after_a_failed_run(self):
        self.expect(self.box.nv("-d", HOST, "-s", "y", STUB_BAD=HOST + "*.conf"), 1, site="failed", tls="failed")
        run = self.expect(self.box.nv("-d", HOST, "-s", "y"), 1, site="failed")
        self.assertRegex(run.out, "An earlier run ended before %s was finished, started 20[0-9-]+ [0-9:]+\\. Unless somebody finished it by hand" % HOST)
        commands = re.findall(r"(?m)^ (rm -rf \S+)$", run.out)
        self.assertEqual(len(commands), 7, run.out)
        # the printed commands remove all of it
        subprocess.run([BASH, "-e"], input="\n".join(commands), universal_newlines=True, check=True, env={"PATH": str(self.box.root / "usr/bin")})
        self.assertEqual([name for name, _ in self.box.tree() if HOST in name], [])
        self.expect(self.box.nv("-d", HOST, "-s", "y"), 0, tls="ok")

    def test_cron_path(self):
        run = self.expect(self.box.nv("-d", HOST, "-s", "lelive", PATH="/nonexistent"), 0, tls="ok")
        self.assertIn("acmetool issue %s live" % HOST, run.calls)

    def test_no_space(self):
        # the vhost file could not be written, and nginx -t passes without it
        for ssl, name in (("n", HOST + ".conf"), ("y", HOST + ".ssl.conf"), ("yd", HOST + ".ssl.conf")):
            with self.subTest(ssl=ssl):
                self.fresh()
                # a folder can not be written to; it appears after the check for an existing site
                self.box.script("usr/bin/chown", "#!%s\nmkdir -p '%s'\n" % (BASH, self.box.root / "usr/local/nginx/conf/conf.d" / (name + "/x")))
                run = self.expect(self.box.nv("-d", HOST, "-s", ssl), 1, site="failed", tls="none" if ssl == "n" else "failed")
                self.assertIn(name + " is missing or empty", run.out)

    def test_log_failure(self):
        for ssl, env, code, site, tls in (("n", {}, 74, "ok", "none"), ("lelive", {}, 74, "ok", "ok"),
                                          ("lelive", dict(STUB_ACME="late"), 75, "ok", "failed"),
                                          ("n", dict(STUB_BAD=HOST + "*.conf"), 1, "failed", "none")):
            for log in ("*_nginx_addvhost_nv.log", "*-remove-cmds-*"):
                with self.subTest(ssl=ssl, env=env, log=log):
                    self.fresh()
                    run = self.expect(self.box.nv("-d", HOST, "-s", ssl, STUB_TEE=log, **env), code, site=site, tls=tls)
                    self.assertEqual("setup log is incomplete" in run.out, log.endswith("nv.log"))

    def test_interrupted(self):
        for env in (dict(STUB_ACME="kill"), dict(STUB_KILL="service nginx restart"), dict(STUB_KILL="openssl req*"),
                    dict(STUB_KILL="curl*letsdebug*")):
            for bad in ("", HOST + "*.conf"):
                with self.subTest(env=env, bad=bad):
                    self.fresh()
                    # nginx -t is fine until the signal comes, as with a file that is only half written
                    run = self.box.nv("-d", HOST, "-s", "lelive", STUB_BAD_LATE=bad, **env)
                    self.assertEqual(run.code, 1, run.out[-2000:])
                    self.assertEqual([line[1] for line in run.results], ["failed"])
                    self.assertIn("Commands to remove what is left of " + HOST, run.out)
                    self.assertEqual(list((self.box.root / "tmp").iterdir()), [])
                    if "openssl" not in str(env):
                        names = sorted(p.name for p in (self.box.root / "usr/local/nginx/conf/conf.d").glob(HOST + "*"))
                        self.assertEqual(names, [HOST + end for end in ((".conf.failed", ".ssl.conf.failed") if bad else (".conf", ".ssl.conf"))])

    def test_closed_terminal(self):
        # tee and the script that would read the status are gone, and the vhost files are still moved aside
        self.box.nv("-d", HOST, "-s", "y", STUB_KILL="service nginx restart", STUB_SIGNAL="HUP", STUB_BAD_LATE=HOST + "*.conf")
        conf = self.box.root / "usr/local/nginx/conf/conf.d"
        for _ in range(100):
            names = sorted(p.name for p in conf.glob(HOST + "*"))
            if names == [HOST + ".conf.failed", HOST + ".ssl.conf.failed"]:
                break
            time.sleep(.1)
        self.assertEqual(names, [HOST + ".conf.failed", HOST + ".ssl.conf.failed"])
        for _ in range(100):
            if "service nginx reload\n" in (self.box.root / "calls").read_text():
                break
            time.sleep(.1)
        time.sleep(.5)

    def test_ftp(self):
        for installed in (True, False):
            for pwgen in (True, False):
                with self.subTest(installed=installed, pwgen=pwgen):
                    self.fresh(PUREFTPD_DISABLED="n")
                    for name, there in (("pure-pw", installed), ("pwgen", pwgen)):
                        if not there:
                            (self.box.root / "usr/bin" / name).unlink()
                    run = self.expect(self.box.nv("-d", HOST, "-s", "n", "-u", "ftpuser"), 0)
                    self.ftp_created(run)
                    self.assertEqual("FTP password auto generated: " + SECRETS[2] in run.out, pwgen)
                    self.assertEqual("installing pure-ftpd" in run.out, not installed)

    def test_ftp_failure(self):
        for fail, bad, code, site in (("pure-pw useradd*", "", 75, "ok"), ("pure-pw mkdb", "", 75, "ok"), ("pure-pw useradd*", HOST + ".conf", 1, "failed")):
            with self.subTest(fail=fail, bad=bad):
                self.fresh()
                run = self.box.nv("-d", HOST, "-s", "n", "-u", "ftpuser", STUB_FAIL=fail, STUB_BAD=bad)
                self.expect(run, code, site=site)
                if code == 75:
                    self.ftp_failed(run, "mkdb" in fail)
        # Pure-FTPd could not be installed
        self.fresh()
        (self.box.root / "usr/bin/pure-pw").unlink()
        run = self.box.nv("-d", HOST, "-s", "n", "-u", "ftpuser", STUB_FAIL="yum*pure-ftpd*")
        self.assertEqual((run.code, run.results), (75, [(HOST, "ok", "none", "none")]), run.out[-2000:])
        self.ftp_failed(run, False)

    def test_no_ftp_user(self):
        # Pure-FTPd is in use on the server, and no FTP user was asked for
        for env in ({}, dict(ftpuser="another")):
            with self.subTest(env=env):
                self.fresh(PUREFTPD_DISABLED="n")
                run = self.expect(self.box.nv("-d", HOST, "-s", "n", **env), 0)
                self.assertNotIn("FTP", run.out)
                self.assertNotIn("pure-pw", run.out + run.calls)

    def test_nested_call(self):
        # acmetool.sh issue for a new site calls nv through vhostsetup
        acmetool = read("addons/acmetool.sh")
        (self.box.root / "usr/bin/nv").symlink_to(self.box.root / (CMM[1:] + "/tools/nv.sh"))
        self.box.put(CMM[1:] + "/nested.sh", "cecho() { echo \"$1\"; }\nMAIN_HOSTNAME=%s\n" % MAINHOST
                     + self.box.moved(function(acmetool, "vhostsetup")) + 'vhostsetup "$1" "$2"\necho "vhostsetup=$?"\n')
        for https, conf in (("", [".conf", ".ssl.conf"]), ("https", [".conf", ".ssl.conf"])):
            for host in ("a%s.example.org" % https, "a%s.example.org" % https):
                exists = (self.box.root / "home/nginx/domains" / host).exists()
                run = self.box.run("nested.sh", host, https, INSTALL_SITE="ok", INSTALL_DONE="y", PUREFTPD_DISABLED="y")
                self.assertEqual(run.results, [(host, "failed" if exists else "ok", "none", "none" if exists else "ok")], run.out[-2000:])
                self.assertIn("vhostsetup=0", run.out)
                self.assertNotIn("acmetool", run.calls)
                for suffix in conf:
                    self.assertTrue((self.box.root / "usr/local/nginx/conf/conf.d" / (host + suffix)).is_file())


MENU2 = {"n": "n\nn\n", "y": "y\nn\n", "le": "y\ny\ny\nn\ny\n1\n", "led": "y\ny\ny\nn\ny\n2\n", "lelive": "y\ny\ny\nn\ny\n3\n",
         "lelived": "y\ny\ny\nn\ny\n4\n"}


class Menu2(Case):
    """centmin.sh and centmin-cli.sh: the menu arms go back to the menu, addvhost gives its status."""

    ENTRIES = (("centmin.sh", "menu", "2"), ("centmin-cli.sh", "addvhost"), ("centmin.sh", "addvhost"), ("centmin-cli.sh", "menu", "2"))

    def each(self, answers, code, check, entries=ENTRIES, host=HOST, existing=False, config=None, without=None, **env):
        for entry in entries:
            with self.subTest(entry=entry, answers=answers, env=env):
                self.fresh(**config or {})
                if without:
                    (self.box.root / "usr/bin" / without).unlink()
                if existing:
                    self.box.put("home/nginx/domains/%s/public/index.php" % HOST, "mine\n")
                before = self.box.tree()
                run = self.box.run(*entry, stdin="y\n" + host + "\n" + answers, **env)
                if "menu" in entry:
                    self.assertEqual((run.code, run.out.count("MENU_RETURNED")), (0, 1), run.out[-2000:])
                else:
                    self.assertEqual(run.code, code, run.out[-2000:])
                if existing:
                    self.assertEqual(self.box.tree(), before)
                check(run)

    def test_modes(self):
        for mode, answers in MENU2.items():
            def check(run, failed=False):
                self.expect(run, run.code, tls="none" if mode == "n" else "failed" if failed else "ok")
                orders = [c for c in run.calls.splitlines() if c.startswith("acmetool")]
                self.assertEqual(orders, [("acmetool issue " + HOST + " " + ORDERS[mode]).strip()] if mode in ORDERS else [])
                self.assertEqual("vhost ssl for %s FAILED" % HOST in run.out, failed)
                self.assertIn("vhost for %s created successfully" % HOST, run.out)

            entries = self.ENTRIES[:4 if mode == "lelive" else 2]
            self.each(answers, 0, check, entries)
            if mode in ORDERS:
                self.each(answers, 75, lambda run: check(run, True), entries, STUB_ACME="late")

    def test_no_and_invalid(self):
        def check(run):
            self.expect(run, run.code, site="failed")
            self.assertNotRegex(run.calls, r"(?m)^(acmetool|openssl|systemctl reload)")
            self.assertFalse((self.box.root / "home/nginx/domains" / HOST).exists())

        for answers, code in (("y\ny\nn\n", 1), ("y\ny\ny\ny\n", 1), ("y\ny\ny\nn\nn\n", 1), ("y\ny\ny\nn\ny\n9\n", 2)):
            self.each(answers, code, check, self.ENTRIES[:2])
        # the first question
        for script in ("centmin.sh", "centmin-cli.sh"):
            for stdin in ("n\n", ""):
                self.expect(self.box.run(script, "addvhost", stdin=stdin), 1, site="failed", host="none")

    def test_main_hostname(self):
        self.each("", 1, lambda run: self.expect(run, run.code, site="failed", host=MAINHOST), host=MAINHOST.title())

    def test_existing_site(self):
        def check(run):
            self.expect(run, run.code, site="failed")
            self.assertIn("vhost for %s already exists" % HOST, run.out)
            self.assertNotIn("pureftpinstall", run.calls)

        self.each("", 1, check, existing=True, config=dict(PUREFTPD_DISABLED="n"))

    def test_nginx_failure(self):
        def check(run):
            self.expect(run, run.code, site="failed", tls="failed")
            self.assertNotIn("acmetool", run.calls)

        self.each(MENU2["lelive"], 1, check, self.ENTRIES[:2], STUB_FAIL="systemctl reload nginx.service")
        self.each(MENU2["lelive"], 1, lambda run: (check(run), self.set_aside(run, [".conf.failed", ".ssl.conf.failed"])),
                  self.ENTRIES[:2], STUB_BAD=HOST + "*.conf")

    def test_neighbour_half_written(self):
        # nginx takes a reload signal and ignores a configuration that fails: test first, then reload
        def check(run):
            self.expect(run, run.code, tls="ok")
            calls = [c for c in run.calls.splitlines() if c.startswith(("nginx -t", "systemctl reload"))]
            self.assertEqual(calls, ["nginx -t"] * 4 + ["systemctl reload nginx.service", "nginx -t"])

        self.each(MENU2["y"], 0, check, self.ENTRIES[:2], STUB_FAIL="2-3@nginx -t")

    def test_refused_after_the_last_question(self):
        # answers fed to the menu never reach the main menu, and no password is shown for nothing
        def check(run):
            self.assertEqual((run.results[0][1:], run.out.count("LEFT=")), (("failed", "none", "none"), 0), run.out[-2500:])
            self.assertNotRegex(run.out, "FTP (user|pass)[^:]*(entered|generated): ")
            # with FTP enabled, Pure-FTPd is not set up either
            self.assertNotRegex(run.calls, r"(?m)^(acmetool|pure|openssl req|systemctl reload|service)")
            self.assertEqual(self.box.tree(), self.before)

        for host, there, env, code, text in (
                (HOST, "usr/local/nginx/conf/conf.d/%s.conf" % HOST, {}, 1, "%s.conf already exists" % HOST),
                (HOST.title(), "home/nginx/domains/%s/x" % HOST.title(), {}, 1, "already exists"), ("a;b.test", None, {}, 2, "is not a domain name"),
                ("_", None, {}, 2, "is not a domain name"), ("127.0.0.1", None, {}, 2, "is not a domain name"),
                (HOST, None, dict(STUB_FAIL="nginx -t"), 1, "nginx -t fails already")):
            for entry in self.ENTRIES[:2]:
                # anything but y and n sets up Pure-FTPd too, without the questions about its user
                for pure, answers in (("y", ""), ("n", "ftpuser\ny\n"), ("yes", ""), ("", "")):
                    with self.subTest(host=host, there=there, entry=entry, pure=pure):
                        self.fresh(PUREFTPD_DISABLED=pure)
                        if there:
                            self.box.put(there, "mine\n")
                        if (self.box.root / "home/nginx/domains" / HOST).exists():
                            continue  # macOS: both spellings are the same folder, which menu 2 sees at once
                        self.before = self.box.tree()
                        run = self.box.run(*entry, stdin="y\n" + host + "\n" + MENU2["lelive"] + answers, **env)
                        self.assertEqual(run.code, 0 if "menu" in entry else code, run.out[-2500:])
                        self.assertIn(text, run.out)
                        check(run)

    def test_ftp(self):
        ftp = dict(PUREFTPD_DISABLED="n")
        self.each(MENU2["n"] + "ftpuser\ny\n", 0, lambda run: (self.ftp_created(self.expect(run, run.code)), self.ftp_setup(run)), self.ENTRIES[:2], config=ftp)
        self.each(MENU2["n"] + "ftpuser\nn\n" + SECRETS[1] + "\n", 0, lambda run: self.ftp_created(self.expect(run, run.code)),
                  self.ENTRIES[1:2], config=ftp)
        self.each(MENU2["n"] + "ftpuser\ny\n", 0, lambda run: self.ftp_created(self.expect(run, run.code)), self.ENTRIES[1:2],
                  config=ftp, without="pwgen")
        for fail in ("pure-pw useradd*", "pure-pw mkdb"):
            self.each(MENU2["n"] + "ftpuser\ny\n", 75, lambda run: self.ftp_failed(self.expect(run, run.code), "mkdb" in fail),
                      self.ENTRIES[:2], config=ftp, STUB_FAIL=fail)

    def test_later_failure(self):
        for config, fail in ((dict(VHOSTCTRL_CLOUDFLAREINC="y"), "2@systemctl reload nginx.service"),
                             (dict(VHOSTCTRL_AUTOPROTECTINC="n"), "3@nginx -t"), (None, "3@nginx -t")):
            self.each(MENU2["n"], 1 if config else 75, lambda run: self.assertEqual(run.results, [(HOST, "failed" if config else "ok", "none", "none")]),
                      self.ENTRIES[1:2], config=config, STUB_FAIL=fail)

    def test_log_failure(self):
        # centmin-cli.sh addvhost keeps no log of its own, only the removal commands
        self.each(MENU2["y"], 74, lambda run: self.expect(run, run.code, tls="ok"), STUB_TEE="*_nginx_addvhost*")

    def test_interrupted(self):
        self.each(MENU2["lelive"], 1, lambda run: self.assertEqual([line[1] for line in run.results], ["failed"]), STUB_ACME="kill")

    def test_after_an_interrupted_run(self):
        for entry in self.ENTRIES:
            with self.subTest(entry=entry):
                self.fresh()
                self.box.run(*entry, stdin="y\n" + HOST + "\n" + MENU2["y"], STUB_KILL="openssl req*", STUB_KILL_WITH="KILL")
                run = self.box.run(*entry, stdin="y\n" + HOST + "\n")
                self.assertIn("An earlier run ended before %s was finished" % HOST, run.out)
                self.assertIn(" rm -rf %s/home/nginx/domains/%s\n" % (self.box.root, HOST), run.out)
                # a finished site of that name gets no such text
                self.fresh()
                self.box.put("home/nginx/domains/%s/public/index.php" % HOST, "mine\n")
                self.assertNotIn("rm", self.box.run(*entry, stdin="y\n" + HOST + "\n").out.split("#deletevhost")[1])


class WordPress(Case):
    """nvwp, which runs centmin-cli.sh addwpvhost, and menu 22 with its questions."""

    def https_home(self, run):
        return [c for c in run.calls.splitlines() if c.startswith("wp option update home") or c.startswith("wp option update siteurl")]

    def test_modes(self):
        for mode in ("n", "y", *WP_ORDERS):
            with self.subTest(mode=mode):
                self.fresh()
                run = self.expect(self.box.nvwp(ssl=mode), 0, app="ok", tls="none" if mode == "n" else "ok")
                self.assertEqual([c for c in run.calls.splitlines() if c.startswith("acmetool")],
                                 ["acmetool issue " + HOST + " " + WP_ORDERS[mode]] if mode in WP_ORDERS else [])
                scheme = "http" if mode == "n" else "https"
                self.assertEqual(self.https_home(run), [] if mode == "n" else
                                 ["wp option update %s https://%s --allow-root" % (name, HOST) for name in ("home", "siteurl")])
                self.assertRegex(run.out, r"(?m)%s://\S+@%s/wp-login\.php$" % (scheme, HOST))
                self.assertIn("vhost for %s wordpress setup successfully" % HOST, run.out)
                # nginx -t passes for every other site during the WordPress install
                self.assertEqual([line for line in (self.box.root / "missing").read_text().splitlines() if "/wpincludes/" in line or "/autoprotect/" in line], [])
                self.assertIn("Subject: %s Wordpress Installed" % HOST, (self.box.root / "mail").read_text())

    def test_failed_order(self):
        # le and lelive: the http vhost still works. led and lelived: only https is left once
        # acmetool.sh has switched the vhosts
        for mode, arg in WP_ORDERS.items():
            for how in ("late", "early"):
                with self.subTest(mode=mode, how=how):
                    self.fresh()
                    run = self.expect(self.box.nvwp(ssl=mode, STUB_ACME=how, CMWP_SUBDIR="blog"), 75, app="ok", tls="failed")
                    https = mode in ("led", "lelived") and how == "late"
                    self.assertEqual(len(self.https_home(run)), 2 if https else 0)
                    self.assertRegex(run.out, r"(?m)%s://\S+@%s/blog/wp-login\.php$" % ("https" if https else "http", HOST))
                    self.assertRegex(run.out, r"until this command works:\n\S+/addons/acmetool\.sh issue %s %s\n" % (HOST, arg))
                    self.assertEqual("wp option update home https://%s/blog --allow-root" % HOST in run.out, not https)
                    logins = next((self.box.root / LOGS[1:]).glob("*-logins-http-pass.log")).read_text()
                    self.assertRegex(logins, r"(?m)^%s://" % ("https" if https else "http"))

    def test_wordpress_failure(self):
        for step in ("download", "config", "install"):
            with self.subTest(step=step):
                self.fresh()
                run = self.expect(self.box.nvwp(ssl="lelive", STUB_FAIL="wp core %s*" % step), 1, app="failed", tls="failed")
                self.assertNotIn("acmetool", run.calls)
                self.assertEqual(self.https_home(run), [])
                self.assertIn("wordpress setup FAILED", run.out)
                self.assertIn("Wordpress Install FAILED", (self.box.root / "mail").read_text())
                self.assertTrue((self.box.root / "root/tools" / ("wp_uninstall_%s.sh" % HOST)).is_file())
        self.fresh()
        run = self.expect(self.box.nvwp(ssl="y", STUB_FAIL="systemctl restart php-fpm.service"), 1, app="failed", tls="ok")
        self.assertNotIn("WordPress was not installed", run.out)

    def test_way_back_without_wordpress(self):
        # a page cache can not be repaired without WordPress: the steps shown lead to a new install
        for step in ("download", "config", "install"):
            with self.subTest(step=step):
                self.fresh()
                run = self.expect(self.box.nvwp(STUB_FAIL="wp core %s*\nwp plugin install cache-enabler *" % step), 1, app="failed", tls="ok")
                self.assertNotIn("wpcache migrate", run.out)
                name = re.search(r"^Wordpress DB Name: (\S+)$", run.out, re.M).group(1)
                self.assertIn("WordPress was not installed on %s, see the messages above\n" % HOST, run.out)
                self.assertIn("delete this unfinished site and run the install again:\n %s/root/tools/wp_uninstall_%s.sh\n"
                              "this script does not delete the database %s, to delete it too:\n mariadb-admin drop %s\n" % (self.box.root, HOST, name, name), run.out)
                self.expect(self.box.nvwp(), 1, site="failed")
                self.assertEqual(self.uninstall()[0], 0)
                self.expect(self.box.nvwp(), 0, app="ok", tls="ok")
        # WordPress is there, and only its cache or PHP-FPM failed
        for fail, code, app in (("wp plugin install cache-enabler *", 75, "partial"),
                                ("wp plugin install cache-enabler *\nsystemctl restart php-fpm.service", 1, "failed")):
            with self.subTest(fail=fail):
                self.fresh()
                run = self.expect(self.box.nvwp(STUB_FAIL=fail), code, app=app, tls="ok")
                self.assertEqual(run.out.count("fix the cause, then run: centmin-cli.sh wpcache migrate %s\n" % HOST), 2)
                self.assertNotIn("WordPress was not installed", run.out)

    def uninstall(self, folder="home/nginx/domains/%s/public" % HOST, **env):
        """Run the uninstall script of the site, from inside its folder."""
        run = subprocess.run([BASH, str(self.box.root / "root/tools" / ("wp_uninstall_%s.sh" % HOST))], input="y\n", cwd=str(self.box.root / folder),
                             env={"PATH": str(self.box.root / "usr/bin"), "LC_ALL": "C", **env}, encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertFalse((self.box.root / "home/nginx/domains" / HOST).exists(), run.stdout)
        return run.returncode, run.stdout, (self.box.root / "cron").read_text()

    def other_sites(self):
        """The cron lines of sites with a longer name, and of one that differs only in the dots."""
        return "".join("1 1 * * * curl http://%s/wp-cron.php?doing_wp_cron\n1 1 * * * echo \"%s cacheenabler cron\" > /dev/null 2>&1\n"
                       "1 1 * * * /root/tools/wp_updater_%s.sh >/dev/null 2>&1\n" % (name, name, name)
                       for name in ("shop." + HOST, "my-" + HOST, HOST + ".sh", HOST + ".shop", HOST.replace(".", "-")))

    def test_cron_lines_beside_other_sites(self):
        # a new site gets its own three lines when sites with a similar name have theirs, and only once
        self.box.put("cron", self.other_sites())
        self.expect(self.box.nvwp(), 0, app="ok", tls="ok")
        lines = (self.box.root / "cron").read_text()
        self.assertTrue(lines.startswith(self.other_sites()), lines)
        own = lines[len(self.other_sites()):]
        self.assertEqual([len(re.findall(pattern % re.escape(HOST), own)) for pattern in ("//%s/wp-cron[.]php", '"%s cacheenabler cron"', "/wp_updater_%s[.]sh ")],
                         [1, 1, 1], own)
        self.assertEqual(len(own.splitlines()), 3)

    def test_uninstall_cron(self):
        other = "1 1 * * * /root/first.sh\n" + self.other_sites()
        half = "#!%s\nIFS= read -r line; printf '%%s\\n' \"$line\"; exit 1\n" % BASH
        none = "#!%s\necho 'no crontab for root' >&2; exit 1\n" % BASH
        for case, env, code, kept in (("inside", {}, 0, other), ("outside", {}, 0, other), ("only this site", {}, 0, "\n"),
                                      ("nginx", dict(STUB_FAIL="systemctl restart nginx"), 1, other), ("no crontab", {}, 0, None),
                                      ("not read", dict(STUB_FAIL="crontab -l"), 1, None), ("not loaded", dict(STUB_FAIL="crontab -"), 1, None),
                                      ("half", {}, 1, None)):
            with self.subTest(case=case):
                self.fresh()
                self.expect(self.box.nvwp(), 0, app="ok", tls="ok")
                lines = (self.box.root / "cron").read_text()
                self.assertEqual(len(lines.splitlines()), 3, lines)
                if case != "only this site":
                    lines = other + lines
                self.box.put("cron", lines)
                if case in ("half", "no crontab"):
                    self.box.script("usr/bin/" + ("sed" if case == "half" else "crontab"), half if case == "half" else none)
                got, out, cron = self.uninstall("root" if case == "outside" else "home/nginx/domains/%s/public" % HOST, **env)
                self.assertEqual((got, cron), (code, lines if kept is None else kept), out)
                self.assertEqual("FAILED: the cron jobs of %s are still there" % HOST in out, case in ("not read", "not loaded", "half"), out)

    def test_nginx_failure(self):
        for env in (dict(STUB_BAD=HOST + "*.conf"), dict(STUB_FAIL="systemctl reload nginx.service")):
            for mode in ("n", "y", "lelived"):
                with self.subTest(env=env, mode=mode):
                    self.fresh()
                    run = self.expect(self.box.nvwp(ssl=mode, **env), 1, site="failed", app="ok", tls="none" if mode == "n" else "failed")
                    if "STUB_BAD" in env:
                        self.set_aside(run, [".conf.failed"] + ([] if mode == "n" else [".ssl.conf.failed"]))
                        self.assertRegex(run.out, r"(?m)^ \S+/root/tools/wp_uninstall_%s\.sh$" % HOST)
                        self.assertRegex(run.out, r"(?m)^ mariadb-admin drop wp\S+db_\d+$")
                    self.assertNotIn("acmetool", run.calls)
                    self.assertEqual(self.https_home(run), [])

    def test_later_failure(self):
        for config, env in ((dict(VHOSTCTRL_CLOUDFLAREINC="y"), {}), ({}, dict(CMWP_WPLOGIN_PROTECT="n"))):
            for fail in ("4@nginx -t", "2@systemctl reload nginx.service"):
                with self.subTest(config=config, env=env, fail=fail):
                    self.fresh(**config)
                    run = self.box.nvwp(ssl="n", STUB_FAIL=fail, **env)
                    other = bool(env) and fail == "4@nginx -t"
                    self.assertEqual((run.code, run.results), (75, [(HOST, "ok", "ok", "none")]) if other else (1, [(HOST, "failed", "ok", "none")]), run.out[-2000:])
                    self.assertEqual("wordpress setup successfully" in run.out, bool(env) and fail == "4@nginx -t")

    def test_neighbour_half_written(self):
        run = self.expect(self.box.nvwp(ssl="n", STUB_FAIL="3-4@nginx -t"), 0, app="ok")
        calls = [c for c in run.calls.splitlines() if c.startswith(("nginx -t", "systemctl reload"))]
        self.assertEqual(calls, ["nginx -t"] * 5 + ["systemctl reload nginx.service", "nginx -t"])

    def test_php_slot(self):
        run = self.expect(self.box.nvwp(ssl="lelive", WP_PHPSLOT="84"), 0, app="ok", tls="ok")
        self.assertIn("systemctl restart php84-fpm.service", run.calls)
        self.fresh()
        run = self.expect(self.box.nvwp(ssl="lelive", WP_PHPSLOT="84", STUB_SLOT="fail"), 75, app="partial", tls="ok")
        self.partial(run, "PHP slot 84")
        self.assertIn("stays on the primary PHP", run.out)
        self.assertIn("vhost for %s wordpress setup successfully" % HOST, run.out)
        # WordPress can not run on an old primary PHP
        self.fresh()
        self.box.script("usr/local/bin/php", "#!" + BASH + "\necho 70300\n")
        self.expect(self.box.nvwp(ssl="y", WP_PHPSLOT="84", STUB_SLOT="fail"), 1, app="failed", tls="ok")
        self.fresh()
        self.expect(self.box.nvwp(ssl="y", WP_PHPSLOT="99"), 2, site="failed")

    def test_part_failure(self):
        for fail, text in (("wp option patch update*", "the page cache"), ("wp option update home*", "the https:// address"),
                           ("wp option update siteurl*", "the https:// address"), ("wp option patch*\nwp option update home*", "the page cache, the https:// address")):
            with self.subTest(fail=fail):
                self.fresh()
                self.partial(self.expect(self.box.nvwp(ssl="y", STUB_FAIL=fail), 75, app="partial", tls="ok"), text)

    def test_page_cache_plugin(self):
        for cache, plugin, code in (("supercache", "wp-super-cache --activate", 75), ("supercache", "wp-super-cache-clear-cache-menu", 0),
                                    ("cacheenabler-legacy", "cache-enabler --version=1.4.9", 75), ("cacheenabler", "cache-enabler", 75)):
            with self.subTest(cache=cache, plugin=plugin):
                self.fresh()
                run = self.box.nvwp("-d", HOST, "-e", "admin@example.org", "-c", cache, STUB_FAIL="wp plugin install %s *" % plugin)
                self.assertIn("wp plugin install " + plugin, run.calls)
                self.expect(run, code, app="partial" if code else "ok", tls="ok")
                if code:
                    self.partial(run, "the page cache")
                    self.assertNotIn("Cache Enabler 1.4.9 is unmaintained", run.out)
                else:
                    self.assertNotIn("but without", run.out)

    def test_page_cache_purge(self):
        # without its plugin the cache of nginx keeps old pages until they expire
        for cache, fail in (("redis", "wp plugin install nginx-helper *"), ("fastcgicache", "wp plugin install nginx-helper *"),
                            ("fastcgicache", "wp option update rt_wp_nginx_helper_options *")):
            with self.subTest(cache=cache, fail=fail):
                self.fresh(WP_FASTCGI_CACHE="y")
                run = self.box.nvwp("-d", HOST, "-e", "admin@example.org", "-c", cache, STUB_FAIL=fail,
                                    STUB_MODULES="ngx_cache_purge set-misc-nginx-module redis2-nginx-module ngx_http_redis")
                self.expect(run, 75, app="partial", tls="ok")
                self.partial(run, "the purge of the page cache (Nginx Helper)")

    def partial(self, run, text):
        text = "Wordpress for %s works, but without: %s\n" % (HOST, text)
        mail = (self.box.root / "mail").read_text()
        self.assertIn(text, run.out)
        self.assertIn(text, re.sub(r"\x1b(?:\[[0-9;]*m|\(B)", "", mail))
        self.assertIn("Subject: %s Wordpress Installed, but not complete " % HOST, mail)
        self.assertNotIn("Wordpress for %s FAILED" % HOST, run.out)

    def test_ftp(self):
        good = ("-d", HOST, "-e", "admin@example.org", "-u", "ftpuser")
        for without, env in ((None, {}), ("pwgen", {}), (None, dict(CMWP_FTPPASS=SECRETS[1]))):
            with self.subTest(without=without, env=env):
                self.fresh(PUREFTPD_DISABLED="n")
                if without:
                    (self.box.root / "usr/bin" / without).unlink()
                run = self.expect(self.box.nvwp(*good, **env), 0, app="ok", tls="ok")
                self.ftp_created(run)
                self.ftp_setup(run)
                logins = next((self.box.root / LOGS[1:]).glob("*-logins-ftp.log")).read_text()
                self.assertIn("FTP password: " + (self.box.root / "ftp-stdin").read_text().splitlines()[0], logins)
        for fail in ("pure-pw useradd*", "pure-pw mkdb"):
            with self.subTest(fail=fail):
                self.fresh(PUREFTPD_DISABLED="n")
                # WordPress itself is fine
                self.ftp_failed(self.expect(self.box.nvwp(*good, STUB_FAIL=fail), 75, app="ok", tls="ok"), "mkdb" in fail)
                self.assertNotIn("FTP password created", (self.box.root / "mail").read_text())
        # a variable of the caller is no FTP user of this site: its uninstall script leaves that user alone
        self.fresh()
        run = self.expect(self.box.nvwp(ftpuser="another"), 0, app="ok", tls="ok")
        self.assertNotIn("pure-pw", run.out + run.calls + (self.box.root / "root/tools" / ("wp_uninstall_%s.sh" % HOST)).read_text())
        # a failed page cache beside it still shows
        self.fresh(PUREFTPD_DISABLED="n")
        self.expect(self.box.nvwp(*good, STUB_FAIL="pure-pw useradd*\nwp option patch update*"), 75, app="partial", tls="ok")

    def test_private_log(self):
        self.box.config(LETSENCRYPT_DETECT="y", PUREFTPD_DISABLED="n", VPS_IPSIX_CHECK_DISABLE="y")
        self.box.put("tmp/setupwp.log", "old password\n")
        run = self.expect(self.box.nvwp("-d", HOST, "-e", "admin@example.org", "-u", "ftpuser", CMWP_FTPPASS=SECRETS[1],
                                        CMWP_ADMINUSER="boss", CMWP_ADMINPASS=SECRETS[0]), 0, app="ok", tls="ok")
        self.assertNotIn("setupwp", (self.box.root / "tmp-at-mail").read_text())
        self.assertEqual([p.name for p in (self.box.root / "tmp").iterdir()], [])
        logs = list((self.box.root / LOGS[1:]).glob("setupwp-*.log"))
        self.assertEqual(len(logs), 1)
        self.assertEqual(stat.S_IMODE(logs[0].stat().st_mode), 0o600)
        self.assertRegex(logs[0].name, r"^setupwp-\d{6}-\d{6}-%s\.log$" % HOST)
        mail = (self.box.root / "mail").read_text()
        for text in (*SECRETS[:2], "Wordpress DB Pass: wpdb", "wp-login.php protection Password: p", "To complete setup:"):
            self.assertIn(text, logs[0].read_text())
            self.assertIn(text, mail)
            self.assertIn(text, run.out)

    def test_password_log_is_never_shared(self):
        # a file of that name is there already, whatever the time is
        self.box.script("usr/bin/date", "#!%s\necho 010203-040506\n" % BASH)
        other = self.box.put(LOGS + "/setupwp-010203-040506-%s.log" % HOST, "another login\n")
        self.expect(self.box.nvwp(ssl="n"), 0, app="ok")
        self.assertEqual(other.read_text(), "another login\n")
        self.assertNotIn("another login", (self.box.root / "mail").read_text())
        self.assertIn("Wordpress Admin Pass", (self.box.root / (LOGS[1:] + "/setupwp-010203-040506-%s-2.log" % HOST)).read_text())
        # another site in the same second
        self.expect(self.box.nvwp("-d", "b.example.org", "-e", "b@example.org", "-s", "n"), 0, app="ok", host="b.example.org")
        self.assertNotIn("b.example.org", (self.box.root / (LOGS[1:] + "/setupwp-010203-040506-%s-2.log" % HOST)).read_text())

    def test_log_failure(self):
        for log in ("*_wordpress_addvhost.log", "*/setupwp-*"):
            for env, code, tls in (({}, 74, "ok"), (dict(STUB_ACME="late"), 75, "failed")):
                with self.subTest(log=log, env=env):
                    self.fresh()
                    self.expect(self.box.nvwp(ssl="lelive", STUB_TEE=log, **env), code, app="ok", tls=tls)

    def test_invalid_request(self):
        good = ("-d", HOST, "-e", "admin@example.org")
        before = self.box.tree()
        for args, env, host in (((), None, "none"), (("-d", HOST), {}, HOST), (("-e", "a@example.org"), {}, "none"), ((*good, "-x"), {}, HOST),
                                ((*good, "extra"), {}, HOST), ((*good, "-s", "bogus"), {}, HOST), ((*good, "-c", "bogus"), {}, HOST),
                                (("-d", "a/b", "-e", "a@example.org"), {}, "a_b"), (("-d", HOST, "-e", "not-an-address"), {}, HOST),
                                ((*good, "-c", "redis"), {}, HOST), ((*good, "-c", "fastcgicache"), {}, HOST),
                                (good, dict(CMWP_ADMINUSER="boss", CMWP_ADMINPASS="weak"), HOST),
                                (good, dict(CMWP_ADMINUSER="boss"), HOST), (good, dict(CMWP_SUBDIR="a/b"), HOST),
                                (good, dict(CMWP_LAZYLOAD="maybe"), HOST), (("-d", "a;b.test", "-e", "a@example.org"), {}, "a_b.test"),
                                (("-d", "*.wild.test", "-e", "a@example.org"), {}, "_.wild.test"), (("-d", HOST, "-e", "a@-b.org"), {}, HOST),
                                *((("-d", HOST, "-e", address), {}, HOST) for address in (
                                    "a@example.org\nb@example.org", "a@example.org\nanything", "anything\na@example.org", "a@example.org\n",
                                    "\na@example.org", "a@example.org\r", "a@example.org\x1b")),
                                *((good, {name: value, **admin}, HOST) for value in ("joe\nreboot", "joe\n", "joe\t") for name, admin in (
                                    ("CMWP_FTPUSER", {}), ("CMWP_DISPLAYNAME", {}), ("CMWP_ADMINUSER", dict(CMWP_ADMINPASS=SECRETS[0])))),
                                (good, dict(CMWP_ADMINUSER="boss", CMWP_ADMINPASS=SECRETS[0] + "\n" + SECRETS[0]), HOST),
                                (good, dict(CMWP_SUBDIR="blog\nblog"), HOST), (("-d", HOST + "\n" + HOST, "-e", "a@example.org"), {}, HOST + "_" + HOST)):
            with self.subTest(args=args, env=env):
                run = self.expect(self.box.nvwp(*args, **env) if env is not None else self.box.run("tools/nvwp.sh"), 2, site="failed", host=host)
                self.assertNotRegex(run.calls, r"(?m)^(acmetool|pure|wp|yum|openssl|mysql)")
                self.assertEqual(self.box.tree(), before)
        self.fresh(LETSENCRYPT_DETECT="n")
        self.expect(self.box.nvwp(*good, "-s", "lelive"), 2, site="failed")

    def test_valid_addresses(self):
        for address in ("me@mail.my-domain.com", "first.last+tag@a-b.c-d.example", "root@localhost"):
            with self.subTest(address=address):
                self.fresh()
                self.expect(self.box.nvwp("-d", HOST, "-e", address, "-s", "n"), 0, app="ok")
        # the menu asks again only for an address that is not valid
        self.fresh()
        run = self.box.run("centmin.sh", "menu", "22", stdin=self.answers().replace("admin@example.org\n1\n", "me@bad_name.org\n1\nme@mail.my-domain.com\n"))
        self.expect(run, 0, app="ok")
        self.assertEqual(run.out.count("make sure email address is valid"), 1)

    def test_spaces_in_the_login(self):
        run = self.expect(self.box.nvwp("-d", HOST, "-e", "admin@example.org", CMWP_ADMINUSER="the  boss", CMWP_ADMINPASS=SECRETS[0] + "  * 1",
                                        CMWP_DISPLAYNAME="The  Boss"), 0, app="ok", tls="ok")
        self.assertIn(" --admin_password=%s  * 1 --admin_name=the  boss --allow-root\n" % SECRETS[0], run.calls)
        self.assertIn(" --display_name=The  Boss --allow-root\n", run.calls)

    def test_cache_modules(self):
        for cache, config in (("redis", {}), ("fastcgicache", dict(WP_FASTCGI_CACHE="y")), ("supercache", {}), ("cacheenabler-legacy", {})):
            with self.subTest(cache=cache):
                self.fresh(**config)
                self.expect(self.box.nvwp("-d", HOST, "-e", "admin@example.org", "-c", cache,
                                          STUB_MODULES="ngx_http_redis redis2-nginx-module ngx_cache_purge set-misc-nginx-module"),
                            0, app="ok", tls="ok")

    def test_existing_site(self):
        for host in (HOST, "xn--bcher-kva.example"):
            self.box.put("home/nginx/domains/%s/public/index.php" % host, "mine\n")
        before = self.box.tree()
        for name, host in ((HOST, HOST), ("b\u00fccher.example", "xn--bcher-kva.example")):
            run = self.expect(self.box.nvwp("-d", name, "-e", "admin@example.org", "-s", "lelive"), 1, site="failed", host=host)
            self.assertIn("already exists", run.out)
            self.assertNotRegex(run.calls, r"(?m)^(acmetool|pure|wp|yum|openssl|mysql|crontab)")
            self.assertEqual(self.box.tree(), before)
            self.expect(self.box.nvwp("-d", name.title(), "-e", "admin@example.org"), 1, site="failed", host=host)
        # an invalid request beside it is still invalid
        self.expect(self.box.nvwp("-d", HOST, "-e", "admin@example.org", "-s", "bogus"), 2, site="failed")
        self.expect(self.box.nvwp("-d", MAINHOST, "-e", "admin@example.org"), 1, site="failed", host=MAINHOST)
        self.fresh()
        self.box.put("usr/local/nginx/conf/conf.d/virtual.conf", "server_name " + MAINHOST.title() + ";\n")
        self.expect(self.box.nvwp("-d", MAINHOST.upper(), "-e", "admin@example.org"), 1, site="failed", host=MAINHOST)

    def test_interrupted(self):
        for env in (dict(STUB_ACME="kill"), dict(STUB_KILL="wp core install*"), dict(STUB_KILL="wp plugin install autoptimize*"),
                    dict(STUB_KILL="wp option update siteurl*"), dict(STUB_KILL="mariadb-admin create*")):
            with self.subTest(env=env):
                self.fresh()
                run = self.box.nvwp(ssl="lelive", **env)
                self.assertEqual((run.code, [line[1] for line in run.results]), (1, ["failed"]), run.out[-2000:])

    def test_interrupted_cron(self):
        # the steps remove the cron lines of this site and of no other
        other = self.other_sites()
        for when, count in (("wp core install*", 1), ("systemctl restart php-fpm*", 3)):
            with self.subTest(when=when):
                self.fresh()
                run = self.box.nvwp(STUB_KILL=when)
                self.assertEqual(run.code, 1, run.out[-2000:])
                lines = (self.box.root / "cron").read_text()
                self.assertEqual(len(lines.splitlines()), count, lines)
                self.box.put("cron", other + lines)
                step = re.findall(r"(?m)^ (crontab -l .*)$", run.out)
                self.assertEqual(len(step), 1, run.out[-2500:])
                subprocess.run([BASH, "-c", step[0]], check=True, env={"PATH": str(self.box.root / "usr/bin"), "LC_ALL": "C"})
                self.assertEqual((self.box.root / "cron").read_text(), other)

    def answers(self, ssl="n\nn\n"):
        #      go on, domain, SSL, theme, editor, gzip, lazyload, display name, subdirectory, admin, wp-login, email, cache, mobile
        return "y\n" + HOST + "\n" + ssl + "n\ny\ny\ny\nn\nn\nn\nn\nadmin@example.org\n1\ny\n"

    def test_menu(self):
        cases = (("y\ny\n3\n", "ok", 2, "ok"), ("y\ny\n3\n", "late", 0, "failed"), ("n\nn\n", "ok", 0, "none"), ("y\nn\n", "ok", 2, "ok"),
                 ("y\ny\n1\n", "late", 0, "failed"), ("y\ny\n2\n", "late", 2, "failed"), ("y\ny\n4\n", "late", 2, "failed"))
        for script, count in (("centmin.sh", 7), ("centmin-cli.sh", 2)):
            for ssl, how, home, tls in cases[:count]:
                with self.subTest(script=script, ssl=ssl, how=how):
                    self.fresh()
                    run = self.box.run(script, "menu", "22", stdin=self.answers(ssl), STUB_ACME=how)
                    self.assertEqual((run.code, run.out.count("MENU_RETURNED")), (0, 1), run.out[-2000:])
                    self.expect(run, 0, app="ok", tls=tls)
                    self.assertEqual(len(self.https_home(run)), home)

    def test_menu_stops(self):
        for answers, host in (("n\n", "none"), ("y\n" + MAINHOST + "\n", MAINHOST), ("y\n" + HOST + "\ny\ny\n7\n", HOST), ("", "none")):
            for script, command, extra in (("centmin.sh", ("menu", "22"), 0), ("centmin-cli.sh", ("menu", "22"), 0), ("centmin-cli.sh", ("addwpvhost",), 1)):
                with self.subTest(answers=answers, script=script, command=command):
                    run = self.box.run(script, *command, stdin=answers)
                    self.expect(run, (2 if "7" in answers else 1) if extra else 0, site="failed", host=host)
                    self.assertEqual(run.out.count("MENU_RETURNED"), 0 if extra else 1)
                    self.assertNotRegex(run.calls, r"(?m)^(acmetool|mariadb-admin create|crontab)")

    def test_refused_after_the_last_question(self):
        # answers fed to the menu never reach the main menu, and no password is shown for nothing
        for host, there, env, code, text in (
                (HOST, "home/nginx/domains/%s/public/index.php" % HOST, {}, 1, "already exists"),
                (HOST.upper(), "usr/local/nginx/conf/conf.d/%s.ssl.conf" % HOST, {}, 1, "already exists"),
                ("*.wild.test", None, {}, 2, "is not a domain name"), (HOST, None, dict(STUB_FAIL="nginx -t"), 1, "nginx -t fails already")):
            for entry in (("centmin.sh", "menu", "22"), ("centmin-cli.sh", "addwpvhost")):
                for pure, ftp in (("y", ""), ("n", "ftpuser\ny\n"), ("yes", ""), ("", "")):
                    with self.subTest(host=host, entry=entry, pure=pure):
                        self.fresh(PUREFTPD_DISABLED=pure)
                        if there:
                            self.box.put(there, "mine\n")
                        before = self.box.tree()
                        # the question about mobile visitors comes after the site is built
                        answers = self.answers("y\ny\n4\n").replace(HOST, host, 1)[:-2] + ftp
                        run = self.box.run(*entry, stdin=answers, **env)
                        self.assertEqual(run.code, 0 if "menu" in entry else code, run.out[-2500:])
                        self.assertIn(text, run.out)
                        self.assertEqual((run.results[0][1:], run.out.count("LEFT=")), (("failed", "none", "none"), 0))
                        self.assertNotRegex(run.out, "FTP (user|pass)[^:]*(entered|generated): ")
                        self.assertNotRegex(run.calls, r"(?m)^(acmetool|mariadb-admin create|crontab|pure|wp |openssl req)")
                        self.assertEqual(self.box.tree(), before)


def parallel():
    """Every test method in its own process, as many at a time as there are processors."""
    names = ["%s.%s" % (case.__class__.__name__, case._testMethodName) for group in unittest.defaultTestLoader.loadTestsFromModule(sys.modules["__main__"])
             for case in group]
    with ThreadPoolExecutor(max(2, min(8, len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count() or 2))) as pool:
        runs = list(pool.map(lambda name: subprocess.run([sys.executable, "-B", __file__, name], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                                         encoding="utf-8", errors="replace"), names))
    bad = [run.stdout for run in runs if run.returncode]
    print("\n".join(bad + ["Ran %d tests, %d failed" % (len(names), len(bad))]))
    return bool(bad)


if __name__ == "__main__":
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)
    if len(sys.argv) == 1:
        sys.exit(parallel())
    unittest.main()
