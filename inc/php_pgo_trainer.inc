# Experimental PHP-FPM replay backends. Called from the configured fpm-build directory.
php_trainer_error() {
  echo "PHP trainer: $*" >&2
  return 1
}

# Source preparation, configure and install all mutate the shared PHP tree and
# /opt/php-pgo-data. Ordinary builds on every EL version share this lock, so they
# never block each other. Replay/BOLT need exclusive use.
php_trainer_lock_build() {
  local lock=/run/centminmod-php-build.lock mode=-s replay=n
  if [[ ( "${PHP_PGO:-n}" = [yY] || "${PHP_PGO_ALWAYS:-n}" = [yY] ) && "${PHP_PGO_TRAINER:-legacy}" != legacy ]]; then
    replay=y
  fi
  if ! command -v flock >/dev/null; then
    [[ "$replay" = n ]] || { php_trainer_error 'FPM replay requires flock'; return 1; }
    [[ -z "${CMM_PHP_SLOT:-}" ]] || { php_trainer_error 'PHP slot builds require flock'; return 1; }
    return 0
  fi
  # PHP slot builds share /svr-setup and /opt/php-pgo-data with the primary PHP
  if [[ "$replay" = y || "${PHP_BOLT:-n}" = [yY] || -n "${CMM_PHP_SLOT:-}" ]]; then mode=-x; fi
  (umask 077; : >> "$lock") && exec {CMM_PHP_BUILD_FD}<"$lock" || return 1
  if ! flock -n "$mode" "$CMM_PHP_BUILD_FD"; then
    exec {CMM_PHP_BUILD_FD}<&-
    unset CMM_PHP_BUILD_FD
    php_trainer_error 'another PHP build holds the source tree lock'; return 1
  fi
  # A fresh install can exit during downloads or compilation. Release the shared
  # file description even if a background process inherited the descriptor.
  if [[ "${1:-}" = install && -z "$(trap -p EXIT)" ]]; then
    trap php_trainer_unlock_build EXIT
  fi
}

php_trainer_unlock_build() {
  if [[ -n "${CMM_PHP_BUILD_FD:-}" ]]; then
    flock -u "$CMM_PHP_BUILD_FD"
    exec {CMM_PHP_BUILD_FD}<&-
    unset CMM_PHP_BUILD_FD
  fi
}

# /tmp and /var/tmp are normally mounted noexec on Centmin Mod.
php_trainer_scratch_parent() {
  local parent=/var/lib/centminmod-php-trainer
  mkdir -m 0711 -- "$parent" 2>/dev/null || [[ -d "$parent" ]] || return 1
  [[ ! -L "$parent" && "$(stat -c '%u:%a' -- "$parent")" = '0:711' ]] ||
    { php_trainer_error "unsafe scratch parent $parent"; return 1; }
  printf '%s\n' "$parent"
}

php_trainer_gcc_version() {
  # Ask the compiler in PHP's generated Makefile. CC can include ccache and a toolset path.
  make -s --no-print-directory --eval 'cmm-compiler: ; @$(CC) -dM -E -x c /dev/null' cmm-compiler |
    awk '/^#define __clang__ / { clang=1 } /^#define __GNUC__ / { major=$3 }
         /^#define __GNUC_MINOR__ / { minor=$3 } /^#define __GNUC_PATCHLEVEL__ / { patch=$3 }
         END { if (!major || clang) exit 1; print major "." minor "." patch }'
}

php_trainer_host_supported() {
  [[ "${CENTOS_TEN:-}" = 10 && "$(uname -m)" = x86_64 && "${PHPVER_ID:-}" =~ ^80[3-6][0-9]{2}$ ]]
}

php_trainer_replay_tools() {
  local tool
  for tool in python3 unshare setpriv mariadb-install-db mariadb mariadbd "$@"; do
    command -v "$tool" >/dev/null || { php_trainer_error "private FPM replay requires $tool"; return 1; }
  done
  id nginx >/dev/null 2>&1 && id mysql >/dev/null 2>&1 ||
    { php_trainer_error 'private FPM replay requires the nginx and mysql users'; return 1; }
}

php_trainer_check_build() {
  local compiler
  case "${PHP_PGO_TRAINER:-legacy}" in
    replay)
      [[ "${PHP_PGO_REPLAY_MANIFEST:-}" = /* && -f "$PHP_PGO_REPLAY_MANIFEST" ]] ||
        { php_trainer_error 'replay requires an absolute PHP_PGO_REPLAY_MANIFEST file'; return 1; } ;;
    *) php_trainer_error "unknown PHP_PGO_TRAINER '${PHP_PGO_TRAINER}'"; return 1 ;;
  esac
  php_trainer_host_supported ||
    { php_trainer_error 'experimental FPM training requires EL10 x86_64 and PHP 8.3.x–8.6.x'; return 1; }
  compiler=$(php_trainer_gcc_version) && [[ "$compiler" = 15.* ]] ||
    { php_trainer_error "experimental FPM training requires GCC 15 (configured compiler: ${compiler:-unknown})"; return 1; }
  echo "PHP trainer: ${PHP_PGO_TRAINER}, PHP_VERSION_ID=$PHPVER_ID, GCC $compiler"
  php_trainer_replay_tools mount nm readelf || return 1
  unshare --net --mount --propagation private -- true ||
    { php_trainer_error 'private FPM replay requires mount and network namespaces'; return 1; }
}

php_trainer_bolt_flags() {
  local compiler
  if ! php_trainer_host_supported || [[ "${CLANG_PHP:-n}" = [yY] ]]; then
    echo "PHP BOLT skipped: experimental build requires EL10 x86_64, PHP 8.3.x–8.6.x and GCC 15"
    return 0
  fi
  if [[ -z "${PHP_BOLT_REPLAY_MANIFEST:-}" ]] &&
     ! [[ "$PHP_PGO" = [yY] && "${PHP_PGO_TRAINER:-legacy}" = replay ]]; then
    echo "PHP BOLT skipped: select a local PHP_BOLT_REPLAY_MANIFEST"
    return 0
  fi
  if [[ -n "${PHP_BOLT_REPLAY_MANIFEST:-}" ]] &&
     ! [[ "$PHP_BOLT_REPLAY_MANIFEST" = /* && -f "$PHP_BOLT_REPLAY_MANIFEST" ]]; then
    echo "PHP BOLT skipped: PHP_BOLT_REPLAY_MANIFEST must be an absolute path to a file"
    return 0
  fi
  compiler=$(php_trainer_gcc_version) && [[ "$compiler" = 15.* ]] ||
    { echo "PHP BOLT skipped: configured GCC is ${compiler:-unknown}"; return 0; }
  if ! command -v flock >/dev/null; then
    echo 'PHP BOLT skipped: the verified artifact cache requires flock'
    return 0
  fi
  source "${BASH_SOURCE[0]%/*}/php_bolt.inc" || return 1
  if ! php_trainer_replay_tools || ! unshare --net -- true; then
    echo 'PHP BOLT skipped: staging replay tools, service users and a private network namespace are required'
    return 0
  fi
  php_bolt_build_supported || return 0
  # Append to the configured flags only for an enabled BOLT build.
  printf '\nCFLAGS_CLEAN += -fno-reorder-blocks-and-partition\nCXXFLAGS_CLEAN += -fno-reorder-blocks-and-partition\nEXTRA_LDFLAGS_PROGRAM += -Wl,--emit-relocs,--build-id\n' >> Makefile || return 1
  echo "PHP BOLT: PHP_VERSION_ID=$PHPVER_ID, GCC $compiler"
  # shellcheck disable=SC2034 # Read by both PHP build paths.
  CMM_PHP_BOLT_FLAGS=y
}

# Content-addressed cache. An explicitly supplied offline file always gets verified.
php_trainer_artifact() (
  local cache=$1 name=$2 digest=$3 url=$4 offline=$5 target part='' observed parent perm
  umask 077
  [[ "$digest" =~ ^[a-f0-9]{64}$ ]] || { php_trainer_error 'invalid release pin'; exit 1; }
  mkdir -p -- "$cache" && [[ -d "$cache" && -O "$cache" && ! -L "$cache" ]] &&
    [[ "$(stat -c %a -- "$cache")" = 700 ]] ||
    { php_trainer_error "expected a private, owner-only cache at $cache"; exit 1; }
  parent=${cache%/*}
  perm=$(stat -c %a -- "$parent") && [[ -O "$parent" && "$cache" = "$(realpath -- "$cache")" ]] &&
    (( (8#$perm & 022) == 0 )) || { php_trainer_error "unsafe cache parent $parent"; exit 1; }
  exec 9<"$cache" && flock -w 120 9 || { php_trainer_error 'could not lock the archive cache'; exit 1; }
  target="$cache/$digest-$name"
  if [[ -n "$offline" || ! -e "$target" ]]; then
    part=$(mktemp "$cache/.part.XXXXXXXXXX") || exit 1
    trap 'rm -f -- "$part"' EXIT
    if [[ -n "$offline" ]]; then
      [[ "$offline" = /* && -f "$offline" ]] && cp -- "$offline" "$part" ||
        { php_trainer_error "could not read offline $name"; exit 1; }
    else
      curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' \
        --connect-timeout 15 --max-time 180 --retry 2 --output "$part" -- "$url" || exit 1
    fi
  fi
  [[ ! -L "${part:-$target}" && -f "${part:-$target}" ]] || exit 1
  observed=$(sha256sum < "${part:-$target}") || exit 1
  [[ "${observed%% *}" = "$digest" ]] ||
    { php_trainer_error "SHA-256 mismatch for $name"; exit 1; }
  if [[ -n "$part" ]]; then mv -fT -- "$part" "$target" || exit 1; fi
  printf '%s\n' "$target"
)

php_trainer_bundle() {
  local work=$1 mode=$2 version=0.1.0-rc.4 digest='29c90e0943c86000d38614d16983d7dcf20db7ce182676591adf1bba932c2b37'
  local name="php-pgo-trainer-$version" archive url
  url="https://github.com/centminmod-org/php-pgo-trainer/releases/download/v$version/$name.tar.gz"
  archive=$(php_trainer_artifact /var/cache/centminmod/php-pgo-trainer "$name.tar.gz" \
    "$digest" "$url" "${PHP_PGO_TRAINER_ARCHIVE:-}") || return 1
  # Extract only regular files and directories, into a new tree with controlled permissions.
  python3 -I - "$archive" "$work" "$name" "$mode" <<'PY' || return 1
import json, re, shutil, sys, tarfile
from pathlib import Path
archive, dest, top, mode = sys.argv[1:]
root = Path(dest)
with tarfile.open(archive, 'r:gz') as tar:
    seen = set()
    size = 0
    for entry in tar:
        path = entry.name.split('/')
        size += entry.size
        if (path[0] != top or any(not re.fullmatch(r'[A-Za-z0-9._-]+', name)
                                  or name in ('.', '..') for name in path)
                or entry.name in seen or len(seen) > 1024 or size > 32 * 1024**2
                or not (entry.isdir() or entry.isreg())):
            raise SystemExit('Invalid PHP trainer archive member')
        seen.add(entry.name)
        target = root.joinpath(*path)
        if entry.isdir():
            target.mkdir(mode=0o755, parents=True, exist_ok=True)
        else:
            target.parent.mkdir(mode=0o755, parents=True, exist_ok=True)
            with tar.extractfile(entry) as source, target.open('xb') as output:
                shutil.copyfileobj(source, output)
            target.chmod(0o644)
modes = json.loads((root / top / 'manifest.json').read_bytes())['modes']
if not isinstance(modes, list) or mode not in modes:
    raise SystemExit('PHP trainer: selected mode is unavailable in this release: ' + mode)
PY
  [[ -f "$work/$name/runner/replay.py" && -f "$work/$name/manifest.json" ]] ||
    { php_trainer_error 'pinned archive is missing its runner or manifest'; return 1; }
  printf '%s\n' "$work/$name"
}

php_trainer_build() (
  local entry=$1 work bundle profiles helper fpm opcache makefile started=n
  local -a replay jobs
  set -o pipefail
  export LC_ALL=C
  unset GCOV_PREFIX GCOV_PREFIX_STRIP GCOV_ERROR_FILE GCOV_EXIT_AT_ERROR
  echo "PHP trainer: starting $entry build with mode $PHP_PGO_TRAINER"
  local PGO_TRAINER_TMPDIR
  PGO_TRAINER_TMPDIR=$(php_trainer_scratch_parent) || exit 1
  export PGO_TRAINER_TMPDIR
  work=$(mktemp -d "$PGO_TRAINER_TMPDIR/build.XXXXXXXXXX") || exit 1
  # A later ordinary make must also recompile after interrupted generation or use.
  php_trainer_finish() {
    local rc=$?
    trap - EXIT
    if ((rc)); then
      if [[ "$started" = y ]]; then
        make prof-clean >/dev/null || echo 'PHP trainer: unable to clean the failed build tree' >&2
      fi
      echo "PHP trainer: $entry/$PHP_PGO_TRAINER failed. Retry the build from the beginning with the desired trainer." >&2
    fi
    rm -rf -- "$work"
    exit "$rc"
  }
  trap php_trainer_finish EXIT
  trap 'exit 129' HUP
  trap 'exit 130' INT
  trap 'exit 143' TERM
  [[ -f Makefile && ! -L Makefile ]] || exit 1
  bundle=$(php_trainer_bundle "$work" "$PHP_PGO_TRAINER") || exit 1
  profiles="$work/profiles"
  helper="$work/worker-flush.so"
  fpm="$PWD/sapi/fpm/php-fpm"
  opcache="$PWD/modules/opcache.so"
  replay=(--fixture "$PHP_PGO_REPLAY_MANIFEST")
  read -r -a jobs <<< "${MAKETHREADS_PHP:-}"
  # The parent Makefile selects the recursive make flags. Keep PHP's target recipes
  # and all configured compiler/linker flags intact in the working tree.
  grep -qF '$(MAKE) PROF_FLAGS=-fprofile-generate all' Makefile &&
    grep -qF '$(MAKE) PROF_FLAGS=-fprofile-use all' Makefile &&
    grep -qF '$(PROF_FLAGS)' Makefile ||
    { php_trainer_error 'unsupported PHP Makefile PGO recipes'; exit 1; }
  makefile="$work/Makefile.pgo"
  sed -e 's|$(MAKE) PROF_FLAGS=-fprofile-generate all|$(MAKE) EXTRA_LDFLAGS_PROGRAM="$(EXTRA_LDFLAGS_PROGRAM) -Wl,--undefined=__gcov_dump" OPCACHE_SHARED_LIBADD="$(OPCACHE_SHARED_LIBADD) -Wl,--undefined=__gcov_dump" PROF_FLAGS="-fprofile-generate=PROFILE_PATH -fprofile-dir=PROFILE_PATH" all|' \
      -e 's|$(MAKE) PROF_FLAGS=-fprofile-use all|$(MAKE) PROF_FLAGS="-fprofile-use=PROFILE_PATH -fprofile-dir=PROFILE_PATH -fprofile-correction -Werror=coverage-mismatch" all|' \
      -e "s|PROFILE_PATH|$profiles|g" Makefile > "$makefile" || exit 1
  mkdir -m 0700 "$profiles" || exit 1
  started=y
  make prof-clean && make -f "$makefile" "${jobs[@]}" prof-gen || exit 1
  local elf
  local -a generation_elfs=("$fpm")
  if [[ "$PHPVER_ID" =~ ^80[56][0-9]{2}$ ]]; then
    opcache=builtin
  else
    [[ -s "$opcache" ]] || { php_trainer_error 'missing instrumented shared OPcache'; exit 1; }
    generation_elfs+=("$opcache")
  fi
  [[ -x "$fpm" ]] || { php_trainer_error 'missing instrumented FPM'; exit 1; }
  for elf in "${generation_elfs[@]}"; do
    nm -D --defined-only "$elf" | awk '$NF == "__gcov_dump" && $(NF-1) == "T" { found=1 } END { exit !found }' ||
      { php_trainer_error "generation ELF lacks __gcov_dump: $elf"; exit 1; }
  done
  export CMM_WORKER_SOURCE="$bundle/runner/worker-flush.c" CMM_WORKER_MODULE="$helper"
  make -s --eval 'cmm-worker-module: ; $(CC) -I$(top_builddir)/main -I$(top_builddir)/Zend -I$(top_builddir)/TSRM -I$(top_builddir) -I$(top_srcdir) $(CPPFLAGS) $(INCLUDES) -shared -fPIC -O2 "$$CMM_WORKER_SOURCE" -ldl -o "$$CMM_WORKER_MODULE"' cmm-worker-module || exit 1
  mv "$profiles" "$work/bootstrap" && mkdir -m 0700 "$profiles" || exit 1
  local gcov_tool
  gcov_tool=$(make -s --no-print-directory --eval 'cmm-gcov: ; @$(CC) -print-prog-name=gcov-dump' cmm-gcov) &&
    gcov_tool=$(command -v -- "$gcov_tool") || { php_trainer_error 'missing compiler gcov-dump'; exit 1; }
  local -a runner=(python3 -B -E -s "$bundle/runner/replay.py" --fpm "$fpm" --opcache "$opcache" --worker-user nginx)
  "${runner[@]}" "${replay[@]}" --profiles "$profiles" --helper "$helper" --gcov-dump "$gcov_tool" --output "$work/generate.json" ||
    { php_trainer_error 'private worker capture failed'; exit 1; }
  # The runner publishes checked gcda files from the stopped worker into this
  # root-owned directory. The compiler must use the literal generation path.
  python3 -I - "$work/generate.json" "$profiles" <<'PYCAPTURE' || exit 1
import hashlib, json, sys
from pathlib import Path
report = json.loads(Path(sys.argv[1]).read_bytes())
proof = report['gcc']
paths = sorted(Path(sys.argv[2]).glob('*.gcda'))
digest = hashlib.sha256()
for path in paths:
    if path.is_symlink() or not path.is_file() or path.stat().st_uid or path.stat().st_nlink != 1:
        raise SystemExit('PHP trainer: invalid published gcda')
    digest.update(path.name.encode() + b'\0' + hashlib.sha256(path.read_bytes()).digest())
if (not paths or report['errors'] or report['graceful_exit'] is not True
        or proof['files'] != len(paths) or proof['profile_sha256'] != digest.hexdigest()
        or any(proof['max_arcs'].get(f, 0) <= 0 for f in
               ('fpm_request_executing', 'fpm_request_finished', 'execute_ex', 'persistent_compile_file'))):
    raise SystemExit('PHP trainer: incomplete or changed worker capture')
print("PHP trainer: accepted %d worker profile files, SHA-256 %s" % (len(paths), digest.hexdigest()))
print("PHP trainer: verified worker counters", sorted(proof['max_arcs'].items()))
PYCAPTURE
  make prof-clean && make -f "$makefile" "${jobs[@]}" prof-use 2>&1 | tee "$work/use.log" || exit 1
  # Other SAPIs can compile a second copy of a PHP source which the FPM worker
  # never loaded. Check missing-profile diagnostics against exact captured names.
  python3 -I - "$work/use.log" "$profiles" <<'PYUSE' || exit 1
import re, sys
from pathlib import Path
captured = {p.name for p in Path(sys.argv[2]).glob('*.gcda')}
with open(sys.argv[1], errors='replace') as log:
    for line in log:
        if '[-Wmissing-profile]' in line:
            match = re.search(r"'([^']+\.gcda)'", line)
            if not match or Path(match.group(1)).name in captured:
                raise SystemExit('PHP trainer: unresolved profile-use diagnostic: ' + line.rstrip())
PYUSE
  "${runner[@]}" "${replay[@]}" --output "$work/use.json" && [[ -s "$work/use.json" ]] ||
    { php_trainer_error 'final FPM/OPcache request smoke failed'; exit 1; }
  python3 -I - "$work/generate.json" "$work/use.json" <<'PYREPORT' || exit 1
import json, sys
from pathlib import Path
gen, use = (json.loads(Path(path).read_bytes()) for path in sys.argv[1:])
keys = ('schedule_sha256', 'warmup_sha256', 'response_sha256', 'counts', 'warmup_counts', 'settings')
if (any(r['errors'] != 0 or r['graceful_exit'] is not True for r in (gen, use))
        or not gen['gcc'] or sum(use['counts'].values()) < 1
        or any(gen[key] != use[key] for key in keys)):
    raise SystemExit('PHP trainer: final request results differ from the accepted capture')
print("PHP trainer: %d validated requests, schedule %s" %
      (sum(use['counts'].values()), use['schedule_sha256']))
PYREPORT
  echo "PHP trainer: validated $entry/$PHP_PGO_TRAINER FPM and OPcache"
)

php_trainer_bolt_run() (
  local work bundle fixture="${PHP_BOLT_REPLAY_MANIFEST:-${PHP_PGO_REPLAY_MANIFEST:-}}"
  php_bolt_available || exit 1
  local PGO_TRAINER_TMPDIR
  PGO_TRAINER_TMPDIR=$(php_trainer_scratch_parent) || exit 1
  export PGO_TRAINER_TMPDIR
  work=$(mktemp -d "$PGO_TRAINER_TMPDIR/bolt.XXXXXXXXXX") || exit 1
  trap 'rm -rf -- "$work"' EXIT
  trap 'exit 129' HUP
  trap 'exit 130' INT
  trap 'exit 143' TERM
  bundle=$(php_trainer_bundle "$work" replay) || exit 1
  php_bolt_optimize "$bundle" "$fixture" && [[ "${CMM_PHP_BOLT_APPLIED:-n}" = y ]]
)

php_trainer_bolt() {
  if php_trainer_bolt_run; then
    # shellcheck disable=SC2034 # Read by the guarded install branch.
    CMM_PHP_OPT_PAIR_READY=y
  else
    local status=$?
    ((status < 128)) || return "$status"
    echo 'PHP BOLT skipped; retaining the pre-rewrite FPM executable'
  fi
}
