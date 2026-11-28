# Optional post-link optimization of the final build-tree FPM executable.
# The caller prepares the pinned trainer bundle and selects one replay fixture.
php_bolt_tools() {
  local tool
  if [[ $(uname -s) != Linux || $(uname -m) != x86_64 ]]; then
    echo 'PHP BOLT skipped: the branch-sampling backend requires Linux x86-64.' >&2
    return 1
  fi
  for tool in perf perf2bolt llvm-bolt readelf python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
      echo "PHP BOLT skipped: missing $tool in PATH." >&2
      return 1
    fi
  done
}

# Check the PMU before changing the compiler/linker flags. Some hypervisors
# advertise perf but cannot record user-space branch stacks.
php_bolt_build_supported() (
  php_bolt_tools || return 1
  set -o pipefail
  umask 077
  local scratch
  scratch=$(mktemp -d) || return 1
  trap 'rm -rf -- "$scratch"' EXIT
  export PERF_BUILDID_DIR="$scratch/cache" LC_ALL=C
  if ! perf record --no-buildid-cache -e cycles:u -F 997 -j any,u -o "$scratch/perf.data" \
       -- bash -c 'for ((i=0;i<50000;i++)); do :; done' >/dev/null 2>&1 ||
     ! perf script -i "$scratch/perf.data" -F brstack 2>/dev/null |
       awk '{ for (i=1;i<=NF;i++) if ($i ~ /^0x[[:xdigit:]]*[1-9a-fA-F][[:xdigit:]]*\/0x[[:xdigit:]]*[1-9a-fA-F][[:xdigit:]]*\//) ok=1 } END {exit !ok}'; then
    echo 'PHP BOLT skipped: perf could not record and decode user-space branch stacks.' >&2
    return 1
  fi
)

php_bolt_available() {
  php_bolt_tools || return 1
  if [[ ! -x sapi/fpm/php-fpm || -L sapi/fpm/php-fpm ]]; then
    echo 'PHP BOLT skipped: the build-tree FPM executable is unavailable.' >&2
    return 1
  fi
}

php_bolt_optimize() {
  CMM_PHP_BOLT_APPLIED=n
  [[ ${PHP_BOLT:-n} = [yY] ]] || return 0
  php_bolt_available || return 0
  local bundle=${1:-} manifest=${2:-}
  if [[ ! -f "$bundle/runner/replay.py" || ! -f "$manifest" ]]; then
    echo 'PHP BOLT skipped: a verified runner and one replay fixture are required.' >&2
    return 0
  fi
  if LC_ALL=C python3 -I -B - "$bundle" "$manifest" <<'PY'
from contextlib import contextmanager
from hashlib import sha256
import fcntl
import os
from pathlib import Path
import re
import signal
import stat
import subprocess
import sys
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def output(*cmd, **kwargs):
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=900, **kwargs)
    require(result.returncode == 0, '%s failed (exit %d)' %
            (Path(cmd[0]).name, result.returncode))
    return result.stdout.decode('utf-8', 'replace')


def digest(path):
    value = sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            value.update(chunk)
    return value.hexdigest()


def inspect_elf(path):
    header = output('readelf', '-hW', path)
    segments = output('readelf', '-lW', path)
    dynamic = output('readelf', '-dW', path)
    notes = output('readelf', '-nW', path)
    build = re.findall(r'Build ID: ([0-9a-f]+)', notes)
    require(len(build) == 1, 'missing or ambiguous GNU build ID')
    require(re.search(r'Type:\s+DYN\b', header) and re.search(r'\bPIE\b', dynamic),
            'FPM requires a PIE executable')
    require('GNU_RELRO' in segments and re.search(r'BIND_NOW|\bNOW\b', dynamic),
            'FPM requires full RELRO')
    flags = [(row[0], ''.join(row[6:-1])) for row in
             (line.split() for line in segments.splitlines()) if row and row[0] in ('LOAD', 'GNU_STACK')]
    require([f for kind, f in flags if kind == 'GNU_STACK'] == ['RW'],
            'FPM requires a non-executable stack')
    loads = [f for kind, f in flags if kind == 'LOAD']
    require(loads and all('E' not in f or 'W' not in f for f in loads),
            'FPM has an invalid or writable executable load segment')
    interp = re.findall(r'\[Requesting program interpreter: ([^]]+)\]', segments)
    require(len(interp) == 1, 'missing ELF interpreter')
    dependencies = re.findall(r'\((NEEDED|RPATH|RUNPATH)\).*?\[([^]]+)\]', dynamic)
    properties = re.findall(r'(?:x86 (?:feature|ISA needed): [^\n]+)', notes)
    version = output(path, '-n', '-v').splitlines()[0]
    require('(fpm-fcgi)' in version, 'unexpected PHP SAPI')
    return build[0], (interp, dependencies, properties, version)


def optimize():
    os.umask(0o077)
    bundle, manifest = sys.argv[1:]
    sys.path.insert(0, str(Path(bundle).resolve() / 'runner'))
    import replay

    fpm = Path('sapi/fpm/php-fpm').resolve(strict=True)
    opcache = Path('modules/opcache.so').resolve()
    shared = opcache.is_file()
    module_hash = digest(opcache) if shared else 'builtin'
    source_hash = digest(fpm)
    source_stat = fpm.stat()
    require(stat.S_ISREG(source_stat.st_mode) and not source_stat.st_mode & 0o7000,
            'expected an ordinary build-tree executable')
    sections = output('readelf', '-SW', fpm)
    require(re.search(r'\s\.rela\.text\s', sections) and re.search(r'\s\.symtab\s', sections),
            'missing text relocations or ELF symbol table')
    require('.bolt.org.text' not in sections and '.note.bolt_info' not in sections,
            'FPM has already been rewritten')
    build_id, original = inspect_elf(fpm)
    # The working directory and candidate reside on the input filesystem. Only
    # the final rename changes the executable that make install will consume.
    with tempfile.TemporaryDirectory(prefix='.php-bolt-', dir=str(fpm.parent)) as tmp:
        work = Path(tmp)
        data = work / 'perf.data'
        fdata = work / 'worker.fdata'
        candidate = work / 'php-fpm'
        env = dict(os.environ, PERF_BUILDID_DIR=str(work / 'cache'), TMPDIR=tmp)

        @contextmanager
        def record(pid, worker_fpm, worker_opcache):
            require(fpm.samefile('/proc/%d/exe' % pid) and fpm.samefile(worker_fpm),
                    'training worker executable does not match the linked FPM')
            if shared:
                require(worker_opcache and opcache.samefile(worker_opcache) and replay.mapped(pid, opcache),
                        'matching OPcache module is absent from the worker')
            command = ['perf', 'record', '--no-buildid-cache', '-e', 'cycles:u', '-F', '997',
                       '-j', 'any,u', '-o', str(data), '-p', str(pid)]
            with (work / 'record.log').open('wb') as log:
                proc = subprocess.Popen(command, env=env, stdin=subprocess.DEVNULL,
                                        stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
                try:
                    time.sleep(0.3)
                    require(proc.poll() is None, 'perf could not attach to the FPM worker')
                    yield
                    require(proc.poll() is None, 'perf stopped during worker replay')
                finally:
                    if proc.poll() is None:
                        proc.send_signal(signal.SIGINT)
                    try:
                        rc = proc.wait(timeout=20)
                    except subprocess.TimeoutExpired:
                        proc.kill()
                        proc.wait()
                        raise RuntimeError('perf could not finish its recording')
                require(rc in (0, 130, -signal.SIGINT), 'perf recording failed')

        def run(path, name, recording=None):
            evidence = work / (name + '.json')
            argv = ['--fpm', str(path), '--opcache', str(opcache) if shared else 'builtin',
                    '--worker-user', 'nginx', '--output', str(evidence), '--fixture', manifest]
            report = replay.run(replay.parser().parse_args(argv), recording=recording)
            require(report['graceful_exit'] and report['errors'] == 0 and sum(report['counts'].values()) > 0,
                    'FPM replay did not validate any requests')
            binary_hash = digest(path)
            require(report['fpm_sha256'] == binary_hash and
                    report['opcache_sha256'] == (module_hash if shared else binary_hash),
                    'replay evidence does not match the FPM and OPcache inputs')
            return {key: report[key] for key in (
                'schedule_sha256', 'warmup_sha256', 'response_sha256', 'counts', 'warmup_counts', 'settings')}

        before = run(fpm, 'input', record)
        buildids = output('perf', 'buildid-list', '-i', data, env=env)
        require(any(row.split(maxsplit=1) == [build_id, str(fpm)] for row in buildids.splitlines()),
                'perf build ID or file path does not match the input FPM')
        events = output('perf', 'evlist', '-v', '-i', data, env=env)
        require('BRANCH_STACK' in events and 'cycles:u' in events, 'missing user-cycle branch event')
        require(source_hash == digest(fpm), 'linked FPM changed during sampling')
        conversion = output('perf2bolt', '-p', data, '-o', fdata, fpm, env=env)
        counts = re.search(r'read (\d+) samples and (\d+) brstack entries', conversion)
        require(counts and min(map(int, counts.groups())) > 0 and fdata.stat().st_size > 0,
                'perf2bolt found no usable branch samples')
        rewrite = output('llvm-bolt', fpm, '-data=' + str(fdata), '-o', candidate,
                         '-reorder-blocks=ext-tsp', '-reorder-functions=cdsort', '-split-functions',
                         '-split-all-cold', '-split-eh', '-dyno-stats', env=env)
        profiled = re.search(r'(\d+) out of \d+ functions[^\n]*have non-empty execution profile', rewrite)
        changed = re.search(r'basic block reordering modified layout of (\d+) functions', rewrite)
        require(profiled and changed and min(int(profiled[1]), int(changed[1])) > 0,
                'BOLT did not report profiled and reordered functions')
        candidate.chmod(stat.S_IMODE(source_stat.st_mode))
        rewritten_id, rewritten = inspect_elf(candidate)
        require(rewritten == original, 'FPM dependencies, hardening properties or version changed')
        require(rewritten_id != build_id and digest(candidate) != source_hash,
                'BOLT did not produce a distinct executable and build ID')
        require(run(candidate, 'candidate') == before, 'rewritten FPM replay did not match its input')
        require(digest(fpm) == source_hash and (not shared or digest(opcache) == module_hash),
                'FPM or OPcache changed while validating the candidate')
        # Keep the exact original next to the build target for local rollback.
        backup = fpm.with_name('php-fpm.pre-bolt.' + build_id)
        try:
            os.link(fpm, backup)
        except FileExistsError:
            require(stat.S_ISREG(backup.lstat().st_mode) and digest(backup) == source_hash,
                    'existing pre-BOLT backup differs from the linked FPM')
        os.replace(candidate, fpm)
        print('PHP BOLT applied: %s -> %s (%s samples, %s branches, %s profiled functions). '
              'OPcache %s. Original %s' %
              (build_id, rewritten_id, counts[1], counts[2], profiled[1], module_hash, backup.name))


def interrupted(signum, _frame):
    raise SystemExit(128 + signum)


signal.signal(signal.SIGTERM, interrupted)
signal.signal(signal.SIGHUP, interrupted)
try:
    # Use the same build-directory lock as the compiler-profile trainer.
    lock = os.open('.', os.O_RDONLY | os.O_DIRECTORY)
    try:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError('another PHP trainer is using the build directory')
        optimize()
    finally:
        os.close(lock)
except Exception as error:
    # Local route paths and application output can be private.
    detail = type(error).__name__
    if type(error) in (RuntimeError, ValueError):
        detail = str(error)
    elif isinstance(error, OSError) and error.strerror:
        detail = error.strerror
    print('PHP BOLT skipped: %s.' % detail, file=sys.stderr)
    sys.exit(1)
PY
  then
    # The install wrapper reads this to verify the installed FPM/OPcache pair.
    # shellcheck disable=SC2034
    CMM_PHP_BOLT_APPLIED=y
  else
    local result=$?
    if (( result >= 128 )); then return "$result"; fi
    echo 'PHP BOLT did not promote a candidate. Continuing with the build-tree FPM.' >&2
  fi
  return 0
}
