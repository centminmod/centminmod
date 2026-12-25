#!/usr/bin/env bash
# Unified runner for syntax checks and isolated regression tests.
# Safe to run on developer machines, CI containers, and test hosts:
# never installs packages, modifies services, or edits system files unless
# --with-runtime is explicitly passed on an authorized Linux test host.
#
# Usage:
#   bash tools/run-ci-tests.sh [--portable] [--with-runtime]
set -uo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PORTABLE=0
WITH_RUNTIME=0

for arg in "$@"; do
  case "$arg" in
    --portable) PORTABLE=1 ;;
    --with-runtime) WITH_RUNTIME=1 ;;
    -h|--help)
      echo "Usage: $0 [--portable] [--with-runtime]"
      echo "  --portable      run only OS-independent checks (skips GNU/Linux-only tests)"
      echo "  --with-runtime  also run CMM_RUNTIME_TEST=yes tools/test-recompile-runtime.sh"
      exit 0
      ;;
    *)
      echo "Unknown option: $arg" >&2
      exit 2
      ;;
  esac
done

# Ensure TMPDIR points to an exec-capable directory when /tmp is mounted noexec.
if [[ -z "${TMPDIR:-}" ]] && command -v findmnt >/dev/null 2>&1; then
  if findmnt -no OPTIONS /tmp 2>/dev/null | grep -qw noexec; then
    if [[ -w /root ]]; then
      mkdir -p /root/tmp
      export TMPDIR=/root/tmp
    else
      mkdir -p "$REPO_ROOT/.ci-tmp"
      export TMPDIR="$REPO_ROOT/.ci-tmp"
      trap 'rm -rf "$REPO_ROOT/.ci-tmp"' EXIT
    fi
  fi
fi

PASS=0
FAIL=0
SKIP=0
START_ALL=$SECONDS

run_check() {
  local name=$1
  shift
  local t0=$SECONDS
  local out rc
  printf '==> %s ... ' "$name"
  if out=$("$@" 2>&1); then
    rc=0
  else
    rc=$?
  fi
  local dt=$((SECONDS - t0))
  if [[ "$rc" -eq 0 ]]; then
    echo "PASS (${dt}s)"
    PASS=$((PASS + 1))
  elif [[ "$rc" -eq 77 ]]; then
    echo "SKIP (${dt}s)"
    SKIP=$((SKIP + 1))
  else
    echo "FAIL (rc=$rc, ${dt}s)"
    printf '%s\n' "$out" | tail -n 30
    FAIL=$((FAIL + 1))
  fi
}

cd "$REPO_ROOT" || exit 1

# 1. Bash syntax check across all primary scripts and modules.
# One file per bash -n: with more than one it checks only the first.
bash_syntax_check() {
  local f rc=0
  for f in centmin.sh centmin-cli.sh inc/*.inc tools/*.sh addons/*.sh datamanagement/*.sh; do
    bash -n "$f" || { echo "syntax error: $f"; rc=1; }
  done
  return "$rc"
}
run_check "bash -n (core, inc, tools, addons, datamanagement)" bash_syntax_check

# 2. Drift guard and guides privacy check (portable).
run_check "tools/test-centmin-drift.py" python3 tools/test-centmin-drift.py "$REPO_ROOT"

# 3. Portable isolated tests.
run_check "tools/test-web-origin-audit.py" python3 tools/test-web-origin-audit.py
run_check "tools/test-addon-gcc15.py" python3 tools/test-addon-gcc15.py
run_check "tools/test-gcc-toolset15.sh" bash tools/test-gcc-toolset15.sh
run_check "tools/test-nginx-dependency-gcc15.sh" bash tools/test-nginx-dependency-gcc15.sh
run_check "tools/test-openssl-modern.sh" bash tools/test-openssl-modern.sh
run_check "tools/test-wordpress-config.sh" bash tools/test-wordpress-config.sh
run_check "tools/test-site-installers.py" python3 tools/test-site-installers.py

# 4. Linux / GNU coreutils isolated tests.
if [[ "$PORTABLE" -eq 0 && "$(uname -s)" = "Linux" ]]; then
  run_check "tools/test-nginx-pq-groups.py" python3 tools/test-nginx-pq-groups.py
  run_check "tools/test-nginx-recompile.py" python3 tools/test-nginx-recompile.py
  run_check "tools/test-php-recompile.py" python3 tools/test-php-recompile.py
  run_check "tools/test-php-slots.py" python3 tools/test-php-slots.py "$REPO_ROOT"
  run_check "tools/test-postgresql.py" python3 tools/test-postgresql.py
  run_check "tools/test-recompile-shared.py" python3 tools/test-recompile-shared.py
  run_check "tools/test-xenforo-search-observer.py" python3 tools/test-xenforo-search-observer.py
else
  echo "==> Linux/GNU-only suites skipped (OS=$(uname -s), --portable=$PORTABLE)"
  SKIP=$((SKIP + 7))
fi

# 5. Optional live runtime check (requires authorized EL test host with nginx/php-fpm installed).
if [[ "$WITH_RUNTIME" -eq 1 ]]; then
  run_check "tools/test-recompile-runtime.sh" env CMM_RUNTIME_TEST=yes bash tools/test-recompile-runtime.sh "$REPO_ROOT"
fi

TOTAL_DT=$((SECONDS - START_ALL))
echo
echo "Summary: ${PASS} passed, ${FAIL} failed, ${SKIP} skipped (${TOTAL_DT}s)"
[[ "$FAIL" -eq 0 ]]
