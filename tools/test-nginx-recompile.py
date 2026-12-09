#!/usr/bin/env python3
"""Run the actual upgrade body with isolated paths and mocked build/service commands."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
from unittest.mock import patch

root = Path(__file__).resolve().parents[1]
bash = os.environ.get("BASH_BIN", shutil.which("bash"))
upgrade = (root / "inc/nginx_upgrade.inc").read_text()
backup = (root / "inc/nginx_backup.inc").read_text()
mocks = r'''
for fn in cecho funct_mktempfile perl_ipc_cmd_install gethtpasswdsh pagespeeduptasks install_gperftools installopenssl pcre_two_dir_check pcredir_check luajitinstall funct_nginxmodules check_requestscheme sar_call systemctl run_after_nginx_upgrade nginx_deprecate_httptwo_param clear_ps geoinccheck geoipphp mimefix pcre_check_nginx detect_tlsonethree gcc; do eval "$fn() { :; }"; done
checkmap() { echo map >> "$work/trace"; }
# the EL9 post-quantum helper: a failure (a needed removal) takes the install-stage rollback
nginx_pq_groups_update() { echo pq >> "$work/trace"; [[ "$mode" != pqfail ]]; }
checkgeoip() { :; }
nginxbackup() { echo backup >> "$work/trace"; [[ "$mode" != backupfail ]]; }
checknginxmodules() { [[ "$mode" != modulesfail ]]; }
nginx_dependency_compiler() { [[ "$mode" != compilerfail ]]; }
luajitinstall() { [[ "$mode" != luajitfail ]] || return 23; }
nginxzlib_install() { [[ "$mode" != zlibfail ]]; }
nginx_maintenance_on() { echo maintenance_on >> "$work/trace"; nginx_maintenance_active=y; [[ "$mode" != maintenanceonfail ]]; }
nginx_maintenance_off() { echo maintenance_off >> "$work/trace"; [[ "$mode" != maintenanceofffail ]] || return 1; nginx_maintenance_active=n; }
funct_nginxconfigure() { [[ "$mode" != configurefail ]]; }
patchnginx() { [[ "$mode" != patchfail ]]; }
nginx() { echo 'nginx version: nginx/1.31.6'; }
bc() { command cat >/dev/null; echo 0; }
tar() {
  echo "tar $*" >> "$work/trace"
  if [[ "$mode" = *downloadfail ]] || [[ "$mode" = invalidcache && ! -f "$work/downloaded" ]]; then return 2; fi
  [[ "$mode" != extractfail || "$1" != xvfz ]]
}
download_cmd() { echo "download $*" >> "$work/trace"; if [[ "$mode" = invalidcache ]]; then touch "$work/downloaded"; else return 8; fi; }
wget() { echo "wget $*" >> "$work/trace"; return 8; }
make() {
  echo "make $*" >> "$work/trace"
  [[ "$mode" != stagefail || "$*" != *DESTDIR=* ]] || return 7
  [[ "$mode" != makefail || "$1" = clean || "$1" = install ]] || return 1
  [[ "$mode" != installfail || "$1" != install ]] || return 1
  # a live install publishes a new binary; only it fails nginx -t in configtestfail mode
  if [[ "$*" = install ]]; then
    printf '#!/bin/bash\necho "nginx $*" >> "$work/trace"\n[[ "$mode" != configtestfail && "$mode" != awslcrollback ]]\n' > "$work/local/sbin/nginx"
  fi
}
service() { echo "service $*" >> "$work/trace"; [[ "$mode" != restartfail || "$2" != restart ]]; }
sleep() { SECONDS=$((SECONDS + 31)); }
ps() {
  local title=nginx generation=""
  if [[ "$mode" = angie* ]]; then title=angie generation=' #3'; fi
  if [[ "$1" = -p ]]; then echo "$title: master process v1.11.4$generation [nginx]"; return; fi
  if [[ ! -f "$work/switched" ]]; then echo "21 $title: worker process$generation"; return; fi
  if [[ "$mode" = newstopping || "$mode" = angiestopping ]]; then echo "42 $title: worker process is shutting down$generation";
  elif [[ "$mode" != noworkers ]]; then echo "42 $title: worker process$generation"; fi
  if [[ ! -f "$work/draining" || "$mode" = drainhang || "$mode" = angiedrainhang ]]; then echo "21 $title: worker process$generation"; fi
}
kill() {
  if [[ "$1" = -0 ]]; then
    [[ "$2" = 21 || "$2" = 42 ]] || return 1
    [[ "$2" != 42 || ! -f "$work/quit42" ]] || return 1
    [[ "$mode" != newdeath || "$2" != 42 || ! -f "$work/draining" ]]
    return
  fi
  echo "kill $*" >> "$work/trace"
  case "$1" in
    -USR2)
      [[ "$mode" != usr2fail ]] || return 1
      touch "$work/switched"
      case "$mode" in badnewpid) echo 0;; samepid) echo 21;; *) echo 42;; esac > "$work/local/nginx/logs/nginx.pid"
      if [[ "$mode" = badoldbin ]]; then echo 99; else echo 21; fi > "$work/local/nginx/logs/nginx.pid.oldbin"
      ;;
    -WINCH) touch "$work/draining";;
    # old master restarts its workers; when the new master exits it takes back the pid file
    -HUP) [[ "$2" != 21 ]] || rm -f "$work/draining";;
    -QUIT) if [[ "$2" = 42 ]]; then touch "$work/quit42"; rm -f "$work/switched" "$work/local/nginx/logs/nginx.pid.oldbin"; echo 21 > "$work/local/nginx/logs/nginx.pid"; fi;;
  esac
}
DIR_TMP="$work/src" SCRIPT_DIR="$work/absent" CENTMINLOGDIR="$work/logs" AWS_LC_DIR="$work/opt"
NGINX_INSTALL=y NGINXBACKUP=y INITIALINSTALL=n CENTOS_SIX=0
NGINX_HTTP2=y NGINX_DYNAMICTLS=y NGINX_SPDYPATCHED=n NGINX_PAGESPEED=n DYNAMIC_SUPPORT=n NGINXPATCH=y
OPENSSL_VERSION=3.5.8 NGINX_ZERODT=n
case "$mode" in stage*) FPM_NGINX_INSTALLDIR_ENABLE=y; FPM_NGINX_INSTALLDIR="$work/stage";; esac
[[ "$mode" != stageempty ]] || FPM_NGINX_INSTALLDIR=""
case "$mode" in stagerelative) FPM_NGINX_INSTALLDIR=relative-stage;; stageroot) FPM_NGINX_INSTALLDIR=/;; stageslashes) FPM_NGINX_INSTALLDIR=///;; esac
rm() {
  case "$mode" in stageempty|stagerelative|stageroot|stageslashes) [[ "${@: -1}" != "$FPM_NGINX_INSTALLDIR" ]] || return 99;; esac
  [[ "$mode" != stagecleanfail || "${@: -1}" != "$work/stage" ]] || return 13
  command rm "$@"
}
mkdir() { [[ "$mode" != stagedirfail || "${@: -1}" != "$work/stage" ]] || return 14; command mkdir "$@"; }
case "$mode" in live|angielive|angiestopping|angiedrainhang|usr2fail|badnewpid|samepid|badoldbin|noworkers|newstopping|newdeath|drainhang|badoldpid) NGINX_ZERODT=y;; esac
[[ "$mode" != freenginx && "$mode" != freedownloadfail ]] || FREENGINX_INSTALL=y
# AWS-LC: installopenssl replaces the shared libraries before nginx is built
case "$mode" in awslc*) OPENSSL_SYSTEM_USE=n
  installopenssl() { echo installopenssl >> "$work/trace"; echo new > "$AWS_LC_DIR/aws-lc-install/lib64/libssl.so"; };; esac
funct_nginxupgrade "${target:-1.31.6}"
'''


def run(source, script, mode, work):
    env = {key: os.environ[key] for key in ("PATH", "TMPDIR") if key in os.environ}
    env.update(LC_ALL="C", work=str(work), mode=mode)
    return subprocess.run([bash], input=source + "\n" + script, text=True,
                          env=env, cwd=work, capture_output=True, timeout=10)


with tempfile.TemporaryDirectory(prefix="nginx-recompile-") as tmp:
    with patch.dict(os.environ, FPM_NGINX_INSTALLDIR_ENABLE="y",
                    FPM_NGINX_INSTALLDIR=str(Path(tmp) / "inherited-stage"),
                    BASH_ENV=str(Path(tmp) / "inherited-startup.sh")):
        result = run("", '[[ -z ${FPM_NGINX_INSTALLDIR_ENABLE+x} && -z ${FPM_NGINX_INSTALLDIR+x} && -z ${BASH_ENV+x} ]]', "isolation", Path(tmp))
        assert result.returncode == 0, (result.stdout, result.stderr)

    for mode in ("backupfail", "modulesfail", "compilerfail", "luajitfail", "zlibfail", "downloadfail",
                 "stagefail", "stagecleanfail", "stagedirfail", "stageempty", "stagerelative", "stageroot", "stageslashes", "stagesuccess",
                 "invalidcache", "freedownloadfail", "extractfail", "configurefail", "makefail", "patchfail", "installfail",
                 "configtestfail", "pqfail", "awslcsuccess", "awslcrollback", "restartfail", "usr2fail", "badnewpid", "samepid",
                 "badoldbin", "noworkers", "newstopping", "newdeath", "drainhang", "badoldpid",
                 "success", "live", "angie", "angielive", "angiestopping", "angiedrainhang", "freenginx", "invalidversion", "maintenanceonfail", "maintenanceofffail"):
        work = Path(tmp) / mode
        for directory in ("logs", "src/nginx-1.31.6", "src/freenginx-1.31.6", "local/sbin", "local/nginx/logs"):
            (work / directory).mkdir(parents=True, exist_ok=True)
        (work / "local/nginx/logs/nginx.pid").write_text("0\n" if mode == "badoldpid" else "21\n")
        if mode.startswith("awslc"):
            (work / "opt/aws-lc-install/lib64").mkdir(parents=True)
            (work / "opt/aws-lc-install/lib64/libssl.so").write_text("old\n")
        binary = work / "local/sbin/nginx"
        binary.write_text('#!/bin/bash\necho "nginx $*" >> "$work/trace"\n')
        binary.chmod(0o700)
        source = upgrade.replace("/usr/local/", str(work / "local") + "/")
        script = mocks if mode != "invalidversion" else 'target="1.31.6 /tmp/unsafe"\n' + mocks
        result = run(source, script, mode, work)
        trace = (work / "trace").read_text() if (work / "trace").exists() else ""
        expected_success = mode in ("success", "awslcsuccess", "live", "angie", "angielive", "freenginx", "invalidcache", "stagesuccess", "drainhang", "angiedrainhang")
        assert (result.returncode == 0) == expected_success, (mode, result.returncode, result.stderr, result.stdout)
        assert "nginx -s stop" not in trace, mode
        assert "backup\nmap\n" in trace or mode in ("backupfail", "invalidversion"), (mode, trace)
        if mode == "backupfail":
            assert "map\n" not in trace, mode
        if mode in ("backupfail", "modulesfail", "compilerfail", "luajitfail", "zlibfail", "downloadfail", "freedownloadfail",
                    "extractfail", "configurefail", "makefail", "patchfail", "invalidversion"):
            assert "maintenance_" not in trace and "make install" not in trace, (mode, trace)
        if mode in ("stagefail", "stagecleanfail", "stagedirfail", "stageempty", "stagerelative", "stageroot", "stageslashes"):
            assert "maintenance_" not in trace and "make install\n" not in trace, (mode, trace)
            assert "service nginx restart" not in trace and "kill -USR2" not in trace, (mode, trace)
            assert result.returncode == {"stagefail": 7, "stagecleanfail": 13, "stagedirfail": 14}.get(mode, 1), (mode, result.returncode)
        if mode == "stagesuccess":
            assert trace.index("make install DESTDIR=") < trace.index("maintenance_on") < trace.index("make install\n"), trace
        if mode in ("maintenanceonfail", "installfail", "configtestfail", "pqfail", "awslcrollback"):
            assert "service nginx restart" not in trace and "kill -USR2" not in trace, (mode, trace)
        recovered = ("maintenanceonfail", "installfail", "configtestfail", "pqfail", "awslcrollback", "restartfail", "usr2fail", "badnewpid",
                     "samepid", "badoldbin", "noworkers", "newstopping", "angiestopping", "newdeath", "badoldpid")
        if mode in recovered:
            # The previous build is restored and serving before maintenance is left;
            # the old master is never told to quit.
            assert trace.index("maintenance_on") < trace.rindex("maintenance_off"), (mode, trace)
            assert "kill -QUIT 21" not in trace, (mode, trace)
            assert "configtestfail" not in binary.read_text(), (mode, binary.read_text())
            assert (work / "local/nginxbackup/upgrade-snapshot/nginx").exists(), mode
            assert (work / "local/nginx/logs/nginx.pid").read_text().strip() == ("0" if mode == "badoldpid" else "21"), mode
            assert not (work / "local/nginx/logs/nginx.pid.oldbin").exists() or mode == "badoldbin", mode
        if mode in ("badoldbin", "noworkers", "newstopping", "angiestopping", "newdeath"):
            assert "kill -QUIT 42" in trace, (mode, trace)
        if mode in ("usr2fail", "badnewpid", "samepid", "badoldbin", "noworkers", "newstopping", "angiestopping", "badoldpid"):
            assert "kill -WINCH" not in trace, (mode, trace)
        if mode == "newdeath":
            assert trace.index("kill -WINCH 21") < trace.index("kill -HUP 21") < trace.index("kill -QUIT 42"), trace
        if mode in ("drainhang", "angiedrainhang"):
            # a drain timeout with a healthy new master finishes the upgrade
            assert trace.index("kill -WINCH 21") < trace.index("kill -QUIT 21") < trace.rindex("maintenance_off"), trace
        if expected_success:
            assert trace.index("make install") < trace.index("nginx -t"), (mode, trace)
            assert trace.index("make install") < trace.index("pq\n") < trace.index("nginx -t"), (mode, trace)
        if mode.startswith("awslc"):
            # the snapshot keeps the AWS-LC libraries the old binary loads; a rollback puts them back
            snap = work / "local/nginxbackup/upgrade-snapshot"
            assert "installopenssl" in trace, (mode, trace)
            assert (snap / "aws-lc-prefix").read_text().strip() == str(work / "opt/aws-lc-install"), mode
            assert (snap / "aws-lc-install/lib64/libssl.so").read_text() == "old\n", mode
            lib = (work / "opt/aws-lc-install/lib64/libssl.so").read_text()
            assert lib == ("new\n" if mode == "awslcsuccess" else "old\n"), (mode, lib)
        if mode == "pqfail":
            assert trace.index("make install") < trace.index("pq\n"), trace
        if mode in ("live", "angielive"):
            assert trace.index("nginx -t") < trace.index("kill -USR2 21") < trace.index("kill -WINCH 21") < trace.index("kill -QUIT 21"), trace
        if mode == "freenginx":
            assert "tar -tzf freenginx-1.31.6.tar.gz" in trace and "tar xvfz freenginx-1.31.6.tar.gz" in trace, trace
        if mode == "downloadfail":
            assert "wget https://nginx.org/download/nginx-1.31.6.tar.gz -O nginx-1.31.6.tar.gz" in trace, trace
        if mode == "freedownloadfail":
            assert "wget https://freenginx.org/download/freenginx-1.31.6.tar.gz -O freenginx-1.31.6.tar.gz" in trace, trace
            assert "https://nginx.org/" not in trace and "https://centminmod.com/" not in trace, trace
        if mode == "invalidcache":
            assert "download https://nginx.org/download/nginx-1.31.6.tar.gz" in trace and "wget " not in trace, trace

    # tools/autoupdate.sh extracts only nginx_upgrade_restore: it restores the AWS-LC
    # libraries from the recorded path with no AWS_LC_* settings.
    work = Path(tmp) / "awslcsuccess"
    source = upgrade.replace("/usr/local/", str(work / "local") + "/")
    start = source.index("nginx_upgrade_restore() {")
    restore = source[start:source.index("\n}\n", start) + 3]
    result = run(restore, "unset AWS_LC_DIR\nnginx_snapshot_ready=y DT=autoupdate\nnginx_upgrade_restore\n", "autoupdate-restore", work)
    assert result.returncode == 0, (result.stdout, result.stderr)
    assert (work / "opt/aws-lc-install/lib64/libssl.so").read_text() == "old\n"
    assert (work / "opt/aws-lc-install.failed-autoupdate/lib64/libssl.so").read_text() == "new\n"

    # The AWS-LC build stops on any failed step, leaves the installed prefix and its
    # stamp alone unless the whole staged install worked, keeps the caller's cwd,
    # TMPDIR and compiler flags, and builds without the flags exported for nginx.
    openssl = (root / "inc/openssl_install.inc").read_text()
    start = openssl.index("aws_lc_cmake_args() {")
    end = openssl.index("aws_lc_build() (")
    awslc = openssl[start:openssl.index("\n)\n", end) + 3]
    for mode, status, lib in (("clonefail", 1, "old"), ("cmakefail", 1, "old"), ("testsfail", 1, "old"),
                              ("installfail", 1, "old"), ("nocrypto", 1, "old"), ("emptyssl", 1, "old"),
                              ("built", 0, "new"), ("fresh", 0, "new"), ("commit", 0, "new")):
        work = Path(tmp) / ("awslc-build-" + mode)
        (work / "src").mkdir(parents=True)
        (work / "tmp0").mkdir()
        if mode != "fresh":
            (work / "opt/aws-lc-install/lib64").mkdir(parents=True)
            (work / "opt/aws-lc-install/lib64/libssl.so").write_text("old\n")
            (work / "opt/aws-lc-install/.centminmod-aws-lc").write_text("version=old\n")
        result = run(awslc.replace("/home/buildtmp", str(work / "buildtmp")), r'''
DIR_TMP="$work/src" AWS_LC_DIR="$work/opt" AWS_LC_VERSION=v5.15.0 AWS_LC_SWITCH_BUILD_TESTS=y TMPDIR="$work/tmp0"
[[ "$mode" != commit ]] || AWS_LC_VERSION=0123abcd
gcc() { echo 15.2.1; }
git() {
  echo "git $*" >> "$work/trace"
  [[ "$mode" != clonefail ]] || return 128
  # a commit is not a tag: the shallow --branch clone fails and the full clone runs
  [[ "$mode" != commit || "$2" != --depth ]] || return 128
  [[ "$1" != clone ]] || mkdir aws-lc
}
cmake3() {
  echo "cmake3 $*" >> "$work/trace"
  [[ -z "${CFLAGS+x}${CXXFLAGS+x}${CPPFLAGS+x}${LDFLAGS+x}" && "$CC" = gcc ]] || return 5
  [[ "$mode" != cmakefail ]]
}
ninja-build() {
  case "$1" in
    run_tests) [[ "$mode" != testsfail ]] ;;
    install) [[ "$mode" != installfail ]] || return 1
      mkdir -p "$DESTDIR$AWS_LC_DIR/aws-lc-install/include/openssl" "$DESTDIR$AWS_LC_DIR/aws-lc-install/lib64"
      echo ssl > "$DESTDIR$AWS_LC_DIR/aws-lc-install/include/openssl/ssl.h"
      if [[ "$mode" = emptyssl ]]; then : > "$DESTDIR$AWS_LC_DIR/aws-lc-install/lib64/libssl.so"; else echo new > "$DESTDIR$AWS_LC_DIR/aws-lc-install/lib64/libssl.so"; fi
      [[ "$mode" = nocrypto ]] || echo crypto > "$DESTDIR$AWS_LC_DIR/aws-lc-install/lib64/libcrypto.so" ;;
  esac
}
export CFLAGS=-O3 CXXFLAGS=-march=native LDFLAGS=-Wl,-zexample
before=$PWD; CC=outer-cc; aws_lc_build; rc=$?
[[ "$PWD" = "$before" && "$TMPDIR" = "$work/tmp0" && "$CC" = outer-cc && "$CXXFLAGS" = -march=native && "$LDFLAGS" = -Wl,-zexample ]] || exit 99
exit "$rc"
''', mode, work)
        assert result.returncode == status, (mode, result.returncode, result.stdout, result.stderr)
        assert (work / "opt/aws-lc-install/lib64/libssl.so").read_text() == lib + "\n", mode
        assert not (work / "opt/aws-lc-install.new").exists() and not (work / "opt/aws-lc-install.old").exists(), mode
        stamp = (work / "opt/aws-lc-install/.centminmod-aws-lc").read_text()
        if lib == "old":
            assert stamp == "version=old\n", (mode, stamp)
            continue
        fields = dict(line.split("=", 1) for line in stamp.splitlines())
        assert fields["version"] == ("0123abcd" if mode == "commit" else "5.15.0") and fields["method"] == "source", fields
        assert fields["tests"] == "y" and fields["gcc"] == "15.2.1", fields
        assert fields["libssl"] == hashlib.sha256(b"new\n").hexdigest(), fields
        assert fields["libcrypto"] == hashlib.sha256(b"crypto\n").hexdigest(), fields
        trace = (work / "trace").read_text()
        assert "-DCMAKE_INSTALL_RPATH=" + str(work / "opt/aws-lc-install/lib64") in trace, trace
        if mode == "commit":
            assert "git clone https://github.com/aws/aws-lc\n" in trace and "checkout 0123abcd -b 0123abcd" in trace, trace
        else:
            assert "git clone --depth 1 --branch v5.15.0 https://github.com/aws/aws-lc\n" in trace and "checkout" not in trace, trace

    # The source skip needs a release tag, AWS_LC_FORCECOMPILE off, non-empty key
    # files, and a stamp whose version, method, flags, tests and library hashes all
    # match, plus base.h reporting the version. A different gcc does not force a
    # rebuild: it is recorded for information only.
    helpers = openssl[start:end]
    for case, expected in (("match", 0), ("othergcc", 0), ("force", 1), ("commit", 1), ("newversion", 1),
                           ("libchanged", 1), ("cryptochanged", 1), ("headernewer", 1), ("restored", 1),
                           ("flags", 1), ("tests", 1), ("emptycrypto", 1), ("nostamp", 1), ("noheader", 1)):
        work = Path(tmp) / ("awslc-skip-" + case)
        prefix = work / "opt/aws-lc-install"
        (prefix / "lib64").mkdir(parents=True)
        (prefix / "include/openssl").mkdir(parents=True)
        (prefix / "include/openssl/ssl.h").write_text("ssl\n")
        (prefix / "include/openssl/base.h").write_text('#define AWSLC_VERSION_NUMBER_STRING "%s"\n' % ("5.16.0" if case == "headernewer" else "5.15.0"))
        (prefix / "lib64/libssl.so").write_text("ssl\n")
        (prefix / "lib64/libcrypto.so").write_text("crypto\n")
        result = run(helpers, r'''
AWS_LC_DIR="$work/opt" AWS_LC_VERSION=v5.15.0 AWS_LC_SWITCH_BUILD_TESTS=n AWS_LC_FORCECOMPILE=n
prefix="$AWS_LC_DIR/aws-lc-install"
gcc() { echo 14.4.1; }
aws_lc_write_stamp "$prefix" "$prefix" || exit 90
case "$mode" in
  othergcc) sed -i 's/^gcc=.*/gcc=15.2.1/' "$prefix/.centminmod-aws-lc" ;;
  force) AWS_LC_FORCECOMPILE=y ;;
  commit) AWS_LC_VERSION=0123abcd ;;
  newversion) AWS_LC_VERSION=v5.16.0 ;;
  libchanged) echo other > "$prefix/lib64/libssl.so" ;;
  cryptochanged) echo other > "$prefix/lib64/libcrypto.so" ;;
  restored) sed -i 's/^method=.*/method=restored/' "$prefix/.centminmod-aws-lc" ;;
  flags) sed -i 's/^flags=.*/flags=0000/' "$prefix/.centminmod-aws-lc" ;;
  tests) AWS_LC_SWITCH_BUILD_TESTS=y ;;
  emptycrypto) : > "$prefix/lib64/libcrypto.so" ;;
  nostamp) rm -f "$prefix/.centminmod-aws-lc" ;;
  noheader) rm -f "$prefix/include/openssl/base.h" ;;
esac
aws_lc_source_current
''', case, work)
        assert result.returncode == expected, (case, result.returncode, result.stdout, result.stderr)

    # Real PCRE caches survive an offline run unchanged, for both versions.
    work = Path(tmp) / "pcre-cache"
    (work / "src/pcre-fixture").mkdir(parents=True)
    (work / "logs").mkdir()
    (work / "src/pcre-fixture/configure").write_text("cached source\n")
    archive = work / "src/pcre.tar.gz"
    with tarfile.open(archive, "w:gz") as cached:
        cached.add(work / "src/pcre-fixture", arcname="pcre-fixture")
    original = archive.read_bytes()
    pcre = (root / "inc/pcre.inc").read_text()
    for action in ("pcredir_check", "pcre_two_dir_check"):
        result = run(pcre, r'''
DIR_TMP="$work/src" CENTMINLOGDIR="$work/logs" DT=test
PCRELINKFILE=pcre.tar.gz PCRETWOLINKFILE=pcre.tar.gz
nginxpcretarball() { echo UNEXPECTED_DOWNLOAD; return 73; }
nginxpcretwotarball() { echo UNEXPECTED_DOWNLOAD; return 73; }
''' + action + '\n', action, work)
        assert result.returncode == 0 and "UNEXPECTED_DOWNLOAD" not in result.stdout, (action, result.stdout, result.stderr)
        assert archive.read_bytes() == original and (work / "src/pcre-fixture/configure").read_text() == "cached source\n"

    # The actual LuaJIT helper retains the first failed Git/build/install status.
    luajit = (root / "inc/luajit.inc").read_text()
    lua_mocks = r'''
DIR_TMP="$work/src" ORESTY_LUANGINX=y LUAJIT_GITINSTALL=y LUAJIT_GITINSTALLVER=2.1 INITIALINSTALL=n
cecho() { :; }; sar_call() { :; }
uname() { echo "$arch"; }
git() {
  echo "git $*" >> "$work/trace"
  case "$mode:$1" in stash:stash) return 21;; pull:pull) return 22;; clone:clone) return 23;; esac
}
make() {
  echo "make $*" >> "$work/trace"
  case "$mode:${1:-build}" in clean:clean) return 31;; build:build|build:XCFLAGS=*|build:PREFIX=*) return 32;; install:install) return 33;; esac
}
[[ "$mode" != disabled ]] || ORESTY_LUANGINX=n
[[ "$mode" != cd ]] || DIR_TMP="$work/missing"
luajitinstall
'''
    for arch in ("x86_64", "aarch64"):
        for mode, status in (("stash", 21), ("pull", 22), ("clone", 23), ("cd", 1), ("clean", 31),
                             ("build", 32), ("install", 33), ("version", 34), ("emptyversion", 1), ("success", 0), ("disabled", 0)):
            work = Path(tmp) / ("lua-" + arch + "-" + mode)
            (work / "src").mkdir(parents=True)
            if mode != "clone":
                tree = work / "src/LuaJIT-2.1"
                (tree / ".git").mkdir(parents=True)
                (tree / "src").mkdir()
                binary = tree / "src/luajit"
                binary.write_text('#!/bin/bash\n[[ "$mode" != version ]] || exit 34\n[[ "$mode" != emptyversion ]] || exit 0\necho "LuaJIT 2.1"\n')
                binary.chmod(0o700)
            result = run(luajit.replace("/usr/local/", str(work / "local") + "/"),
                         "arch=" + arch + "\n" + lua_mocks, mode, work)
            trace = (work / "trace").read_text() if (work / "trace").exists() else ""
            assert result.returncode == status, (arch, mode, result.returncode, result.stdout, result.stderr)
            if mode in ("stash", "pull", "clone", "cd", "clean", "build", "disabled"):
                assert "make install" not in trace, (mode, trace)
            if mode in ("stash", "pull", "clone", "cd", "disabled"):
                assert "make " not in trace, (mode, trace)
            if mode == "success":
                assert ("XCFLAGS=-DLUAJIT_ENABLE_GC64" in trace) == (arch == "x86_64"), trace

    # The real initial-install caller stops when LuaJIT rejects its build.
    work = Path(tmp) / "initial-lua"
    (work / "src").mkdir(parents=True)
    initial = (root / "inc/nginx_install.inc").read_text()
    initial = initial[initial.index("ngxinstallmain() {"):].replace("/usr/local/", str(work / "local") + "/")
    result = run(initial, r'''
DIR_TMP="$work/src" NGINX_INSTALL=y NGINX_VERSION=1.31.6 CENTOS_SEVEN=7
NGINX_PCRE_TWO=n INITIALINSTALL=n OPENSSL_SYSTEM_USE=y
for fn in cecho opt_tcp nginx_dependency_compiler install_gperftools pcredir_check perl_ipc_cmd_install; do eval "$fn() { :; }"; done
rpm() { return 1; }; bc() { cat >/dev/null; echo 0; }
luajitinstall() { return 23; }
nginxzlib_install() { echo UNEXPECTED_ZLIB; }
ngxinstallmain
''', "initial-lua", work)
    assert result.returncode == 23 and "UNEXPECTED_ZLIB" not in result.stdout, (result.returncode, result.stdout, result.stderr)

    # Optional finish reporting cannot mask or manufacture an install failure.
    finish = (root / "inc/centminfinish.inc").read_text()
    finish = finish[finish.index("centminfinish() {"):]
    php_upgrade = (root / "inc/php_upgrade.inc").read_text()
    finish += "\n" + php_upgrade[php_upgrade.index("php_libs_lock_warn() {"):php_upgrade.index("\n########", php_upgrade.index("php_libs_lock_warn() {"))]
    for mode in ("finish-success", "finish-lockfail"):
        work = Path(tmp) / mode
        (work / "repo/tools").mkdir(parents=True)
        (work / "yum.log").touch()
        lock = work / "repo/tools/php-libs-versionlock.sh"
        lock.write_text('#!/bin/bash\necho libs-lock >> "$work/trace"\n[[ "$mode" != finish-lockfail ]] || exit 73\n')
        result = run(finish, r'''
CENTMINLOGDIR="$work" SCRIPT_DIR="$work/repo" YUMLOG_FILE="$work/yum.log"
SCRIPT_VERSION=test DT=test PHP_LIBS_VERSIONLOCK=y TS_INSTALL=y
installchecks() { :; }; nvcheck() { :; }; ps() { echo rsyslog; }
cecho() { echo "$*" >> "$work/trace"; }
curl() { echo optional-curl >> "$work/trace"; return 73; }
centminfinish
''', mode, work)
        trace = (work / "trace").read_text()
        # A failed library lock after a completed install warns instead of failing it.
        assert result.returncode == 0, (mode, result.returncode, result.stdout, result.stderr)
        assert "libs-lock" in trace and "optional-curl" in trace, trace
        assert "Centmin Mod install completed" in trace, trace
        assert ("version locks were not updated" in trace) == (mode == "finish-lockfail"), trace

    # The real module checker must propagate serial and named background failures.
    work = Path(tmp) / "modules"
    (work / "src").mkdir(parents=True)
    checker = upgrade[upgrade.index("checknginxmodules() {"):upgrade.index("\nclear_ps() {")]
    for parallel in ("n", "y"):
        script = r'''
DIR_TMP="$work/src" CONFIGSCANBASE="$work/absent" CM_INSTALLDIR="$work/absent"
NGX_LUANGINXLINKFILE=lua.tar.gz LIBRESSL_LINKFILE=libressl.tar.gz NGX_ZLIBLINKFILE=zlib.tar.gz
LIBRESSL_SWITCH=n NGINX_PAGESPEED=n NGINX_OPENRESTY=n
axelsetup() { :; }; cecho() { :; }; tar() { :; }
libressldownload() { :; }; nginxzlibtarball() { :; }
ngxmoduletarball() { return 23; }; openssldownload() { :; }
grep() { if [[ "$*" = '-c processor /proc/cpuinfo' ]]; then echo 2; else command grep "$@"; fi; }
checknginxmodules
'''
        result = run(checker, "PARALLEL_MODE=" + parallel + "\n" + script, parallel, work)
        assert result.returncode != 0, "module failure swallowed, parallel=" + parallel

    # Real backup helper repairs missing children, preserves cwd and rejects failed tar.
    work = Path(tmp) / "backup"
    (work / "nginx/conf").mkdir(parents=True)
    (work / "nginx/conf/nginx.conf").write_text("events {}\n")
    (work / "backup").mkdir()
    script = 'NGINXDIR="$work/nginx" NGINXBACKUPDIR="$work/backup"\nbefore=$PWD\nnginxbackup || exit 1\n[[ "$PWD" = "$before" ]]\n'
    result = run(backup, script, "backup", work)
    assert result.returncode == 0, result.stderr
    result = run(backup, 'tar() { return 28; }\n' + script, "backupfail", work)
    assert result.returncode != 0, "backup tar failure swallowed"

    # Check the actual maintenance functions, with service mocked and config isolated.
    work = Path(tmp) / "maintenance"
    (work / "local/nginx/conf").mkdir(parents=True)
    (work / "local/nginx/conf/sitestatus.conf").write_text("default 0;\n")
    site = (root / "tools/sitestatus.sh").read_text()
    site = site[site.index("checkstatus() {"):site.index('case "$1" in')]
    site = site.replace("/usr/local/", str(work / "local") + "/")
    for action in ("son", "soff"):
        result = run(site, f'CHECK=n\nsed() {{ :; }}\nservice() {{ [[ "$*" = "nginx reload" ]] || exit 99; return 7; }}\n{action}\n', action, work)
        assert result.returncode == 7, (action, result.returncode, result.stderr)
        result = run(site, f'CHECK=n\nsed() {{ return 9; }}\nservice() {{ echo UNEXPECTED_RELOAD; }}\n{action}\n', action, work)
        assert result.returncode == 9 and "UNEXPECTED_RELOAD" not in result.stdout, (action, result.returncode, result.stdout, result.stderr)

print("PASS: Nginx source, backup, build/staging failures, maintenance/promotion guards, PCRE caches and LuaJIT propagation")
