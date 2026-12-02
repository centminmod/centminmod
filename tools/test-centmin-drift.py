#!/usr/bin/env python3
"""Drift-guard and repository hygiene checks for centmin.sh, centmin-cli.sh, and guides/.

Checks that:
1. centmin.sh and centmin-cli.sh stay synchronized on version metadata,
   top-level default variables (except ENABLE_MENU), and sourced inc/*.inc modules.
2. Public tracked files under guides/ never reference private local-only
   memory bank files (CLAUDE*.md, GEMINI*.md).
3. All Python test scripts in tools/test-*.py compile cleanly.

Usage: python3 tools/test-centmin-drift.py [centminmod-dir]
"""
import py_compile
import re
import sys
from pathlib import Path

ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]

ALLOWED_VAR_DIFFS = {
    "ENABLE_MENU": ("'y'", "'n'"),
}

PRIVATE_DOC_RE = re.compile(r"\b(?:CLAUDE|GEMINI)(?:-[A-Za-z0-9._-]+)?\.md\b")


def strip_inline_comment(value: str) -> str:
    in_single = False
    in_double = False
    escaped = False
    for idx, ch in enumerate(value):
        if escaped:
            escaped = False
            continue
        if ch == "\\" and not in_single:
            escaped = True
            continue
        if ch == "'" and not in_double:
            in_single = not in_single
        elif ch == '"' and not in_single:
            in_double = not in_double
        elif ch == "#" and not in_single and not in_double:
            if idx == 0 or value[idx - 1].isspace():
                return value[:idx].strip()
    return value.strip()


def extract_sourced_paths(text: str) -> set:
    found = set()
    for match in re.finditer(r'^\s*(?:source|\.)\s+"([^"]+)"', text, re.M):
        found.add(match.group(1))
    return found


def parse_effective_vars(script_path: Path) -> dict:
    """Parse top-level VAR=... assignments from script_path and any sourced inc/centmin_*.inc files."""
    text = script_path.read_text()
    files_to_scan = []
    for inc_rel in sorted(extract_sourced_paths(text)):
        m = re.match(r"^\$\{SCRIPT_DIR\}/(inc/centmin_[a-z0-9_]+\.inc)$", inc_rel)
        if m:
            inc_path = ROOT / m.group(1)
            if inc_path.is_file():
                files_to_scan.append(inc_path)
    files_to_scan.append(script_path)

    variables = {}
    for path in files_to_scan:
        for line in path.read_text().splitlines():
            m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)=(.*)$", line)
            if not m:
                continue
            name, raw_val = m.group(1), m.group(2)
            # Only track uppercase config/version variables plus branchname
            if name != "branchname" and not re.match(r"^[A-Z][A-Z0-9_]*$", name):
                continue
            variables[name] = strip_inline_comment(raw_val)
    return variables


def check_centmin_parity():
    cm = ROOT / "centmin.sh"
    cli = ROOT / "centmin-cli.sh"
    assert cm.is_file() and cli.is_file(), "Missing centmin.sh or centmin-cli.sh"

    vars_cm = parse_effective_vars(cm)
    vars_cli = parse_effective_vars(cli)

    for key in ("branchname", "SCRIPT_MAJORVER", "SCRIPT_MINORVER", "SCRIPT_INCREMENTVER"):
        assert key in vars_cm and key in vars_cli, f"Missing metadata key {key}"
        assert vars_cm[key] == vars_cli[key], (
            f"Metadata mismatch for {key}: centmin.sh={vars_cm[key]} vs centmin-cli.sh={vars_cli[key]}"
        )

    mismatches = []
    for key in sorted(set(vars_cm) | set(vars_cli)):
        val_cm = vars_cm.get(key)
        val_cli = vars_cli.get(key)
        if val_cm == val_cli:
            continue
        if key in ALLOWED_VAR_DIFFS and (val_cm, val_cli) == ALLOWED_VAR_DIFFS[key]:
            continue
        mismatches.append(f"  {key}: centmin.sh={val_cm!r} vs centmin-cli.sh={val_cli!r}")

    assert not mismatches, "Variable drift between centmin.sh and centmin-cli.sh:\n" + "\n".join(mismatches)

    src_cm = extract_sourced_paths(cm.read_text())
    src_cli = extract_sourced_paths(cli.read_text())
    only_cm = sorted(src_cm - src_cli)
    only_cli = sorted(src_cli - src_cm)
    assert not only_cm and not only_cli, (
        f"Sourced module drift: only in centmin.sh={only_cm}, only in centmin-cli.sh={only_cli}"
    )
    print(
        f"PASS: centmin.sh and centmin-cli.sh parity verified "
        f"({len(vars_cm)} variables, {len(src_cm)} sourced modules, "
        f"SCRIPT_INCREMENTVER={vars_cm['SCRIPT_INCREMENTVER']})"
    )


def check_guides_privacy():
    guides_dir = ROOT / "guides"
    if not guides_dir.is_dir():
        return
    leaks = []
    for md in sorted(guides_dir.rglob("*.md")):
        for lineno, line in enumerate(md.read_text().splitlines(), 1):
            if PRIVATE_DOC_RE.search(line):
                leaks.append(f"  {md.relative_to(ROOT)}:{lineno}: {line.strip()}")
    assert not leaks, "Private memory-bank reference found in public guides/:\n" + "\n".join(leaks)
    print(f"PASS: guides/ privacy check ({len(list(guides_dir.rglob('*.md')))} files clean)")


def check_python_tests_compile():
    py_tests = sorted((ROOT / "tools").glob("test-*.py"))
    assert py_tests, "No tools/test-*.py files found"
    for path in py_tests:
        py_compile.compile(str(path), doraise=True)
    print(f"PASS: compiled {len(py_tests)} Python test harnesses cleanly")


def main():
    check_centmin_parity()
    check_guides_privacy()
    check_python_tests_compile()


if __name__ == "__main__":
    main()
