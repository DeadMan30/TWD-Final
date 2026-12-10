#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Detect compiler/codegen tricks in decompiled game/<system>/ sources and verify matching.csv flags.

Usage:
  honest.py [--root DIR] [--check-hashes] [PATH ...]

Checks decompiled replacement sources under game/<system>/ (excluding tests/)
for constructs used to force a byte match rather than reflect real source C/C++:
  asm         inline or embedded assembly (__asm, __asm__, asm(...))
  pragma      codegen-altering #pragma (optimize, inline_depth, code_seg, ...)
  noinline    __declspec(noinline), __attribute__((noinline)), __noinline
  forceinline __forceinline, __attribute__((always_inline))
  volatile    volatile qualifiers (unless explicitly allowlisted)
  mask        redundant & 0xffffffff no-op mask
  permuter    perm_t / PERM_* leftovers
  goto        goto statements forcing block order
  do-while-0  do { } while (0) outside a multiline macro
  same-arms   if / else with identical code in both arms
  ifdef       #if/#ifdef/#ifndef/#elif in source files other than _MSC_VER checks
  flags       unknown compiler or flags in symbols/matching.csv

An entry in tools/honest_allow.txt (<relpath> <reason>  # why) lifts one
audited exception for a specific file.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import os
import re
import sys
import tempfile
from pathlib import Path

DEFAULT_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLOWLIST_REL = os.path.join('tools', 'honest_allow.txt')

KNOWN_FLAGSETS = {
    ('msvc-14.16.27023', '/O2 /W4 /WX /fp:precise /DNDEBUG'),
}

PATTERNS = [
    ('asm', r'\b__asm__\b|\b__asm\b|\basm\s*[({]'),
    ('pragma', r'#\s*pragma\s+(?:optimize|inline_depth|inline_recursion|auto_inline|'
               r'code_seg|data_seg|bss_seg|const_seg|function|intrinsic|push|pop|'
               r'warning\s*\(\s*disable|GCC\b|clang\b)'),
    ('noinline', r'__declspec\s*\(\s*noinline\s*\)|__attribute__\s*\(\([^)]*\bnoinline\b|\b__noinline\b'),
    ('forceinline', r'\b__forceinline\b|__attribute__\s*\(\([^)]*\balways_inline\b'),
    ('volatile', r'\bvolatile\b'),
    ('mask', r'&\s*0[xX][fF]{8}[uUlL]*\b'),
    ('permuter', r'\bperm_t\b|\bPERM_[A-Z_]+\b'),
    ('goto', r'\bgoto\b'),
]

SOURCE_EXTS = {'.c', '.cc', '.cpp', '.h', '.hpp'}
C_EXTS = {'.c', '.cc', '.cpp'}
MSC_COND_RE = re.compile(r'^[\s()!&|<>=0-9_A-Za-z]+$')
IDENT_RE = re.compile(r'\b[A-Za-z_][A-Za-z0-9_]*\b')


def strip_comments_and_strings(text: str) -> str:
    """Return text with comments and string/char literal bodies blanked, keeping line numbers."""
    def blank(m: re.Match[str]) -> str:
        s = m.group(0)
        if s[0] in ('"', "'"):
            return s[0] + s[-1]
        return re.sub(r'[^\n]', ' ', s)

    return re.sub(
        r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
        blank,
        text,
        flags=re.S,
    )


def matching_brace_end(text: str, start: int) -> int:
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return i + 1
    return len(text)


def has_same_arms(text: str) -> bool:
    for m in re.finditer(r'\}\s*else\s*\{', text):
        close = m.start()
        depth, i = 0, close
        while i >= 0:
            if text[i] == '}':
                depth += 1
            elif text[i] == '{':
                depth -= 1
                if depth == 0:
                    break
            i -= 1
        first = text[i:close + 1]
        second = text[m.end() - 1:matching_brace_end(text, m.end() - 1)]
        if len(first) > 4 and re.sub(r'\s+', '', first) == re.sub(r'\s+', '', second):
            return True
    return False


def has_do_while_0(text: str) -> bool:
    in_macro = False
    for line in text.splitlines():
        s = line.lstrip()
        is_define = s.startswith('#') and re.match(r'^#\s*define\b', s) is not None
        continued = line.rstrip().endswith('\\')
        if (in_macro or is_define):
            in_macro = continued
            continue
        in_macro = False
        if re.search(r'\bwhile\s*\(\s*(?:0|false)\s*\)', line):
            return True
    return False


def has_nonportable_ifdef(text: str) -> bool:
    for m in re.finditer(r'^[ \t]*#[ \t]*(?:(ifdef|ifndef)|(?:if|elif))\b([^\n]*)', text, re.M):
        directive = m.group(1)
        expr = m.group(2).strip()
        if directive in ('ifdef', 'ifndef'):
            if expr.split()[0] != '_MSC_VER':
                return True
        else:
            if not expr or not MSC_COND_RE.match(expr):
                return True
            idents = set(IDENT_RE.findall(expr)) - {'defined', '_MSC_VER'}
            if idents or '_MSC_VER' not in expr:
                return True
    return False


def load_allowlist(root: Path) -> tuple[dict[str, set[str]], list[str]]:
    allow: dict[str, set[str]] = {}
    errors: list[str] = []
    path = root / ALLOWLIST_REL
    if not path.is_file():
        return allow, errors
    for lineno, raw in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        stripped = raw.strip()
        if not stripped or stripped.startswith('#'):
            continue
        body, sep, note = raw.partition('#')
        parts = body.split()
        if len(parts) < 2 or not sep or not note.strip():
            errors.append(f'{ALLOWLIST_REL}:{lineno}: expected `<relpath> <reason> # <explanation>`')
            continue
        rel = parts[0].replace('\\', '/')
        allow.setdefault(rel, set()).add(parts[1])
    return allow, errors


def collect_default_files(root: Path) -> list[Path]:
    game_dir = root / 'game'
    files: list[Path] = []
    if not game_dir.is_dir():
        return files
    for system_dir in sorted(game_dir.iterdir()):
        if not system_dir.is_dir() or system_dir.name in ('Archives', 'include'):
            continue
        for dp, dns, fns in os.walk(system_dir):
            dns[:] = sorted(d for d in dns if d != 'tests')
            for fn in sorted(fns):
                p = Path(dp) / fn
                if p.suffix in SOURCE_EXTS:
                    files.append(p)
    return files


def scan_source(root: Path, source: Path, allow: dict[str, set[str]]) -> list[str]:
    found: set[str] = set()
    raw = source.read_text(encoding='utf-8', errors='replace')
    stripped = strip_comments_and_strings(raw)
    texts = [stripped]

    for inc in re.findall(r'#\s*include\s*"([^"\n]+)"', raw):
        for folder in (source.parent, root / 'game' / 'include'):
            cand = folder / inc
            if cand.is_file():
                texts.append(strip_comments_and_strings(cand.read_text(encoding='utf-8', errors='replace')))
                break

    if source.suffix in C_EXTS and has_nonportable_ifdef(texts[0]):
        found.add('ifdef')

    # Scan only the source file and any system-local headers (not shared ABI headers for volatile atomics).
    for idx, text in enumerate(texts):
        if idx > 0:
            # Skip shared game/include/twd_game.h for volatile refcount fields, but still inspect for codegen macros.
            check_patterns = [p for p in PATTERNS if p[0] != 'volatile']
        else:
            check_patterns = PATTERNS
        for reason, pattern in check_patterns:
            if re.search(pattern, text):
                found.add(reason)
        if has_same_arms(text):
            found.add('same-arms')
        if has_do_while_0(text):
            found.add('do-while-0')

    try:
        rel = source.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        rel = source.as_posix()
    return sorted(found - allow.get(rel, set()))


def check_matching_csv(root: Path, check_hashes: bool) -> tuple[list[str], list[str]]:
    errs: list[str] = []
    warnings: list[str] = []
    path = root / 'symbols' / 'matching.csv'
    if not path.is_file():
        return errs, warnings
    with open(path, newline='', encoding='utf-8') as f:
        for lineno, r in enumerate(csv.DictReader(f), 2):
            pair = (r.get('compiler', ''), ' '.join(r.get('flags', '').split()))
            if pair not in KNOWN_FLAGSETS:
                errs.append(f"symbols/matching.csv:{lineno}: {r['name']}: unknown compiler/flags {pair!r}")
            if check_hashes and r.get('source') and r.get('source_sha256'):
                src_p = root / r['source']
                if src_p.is_file():
                    cur_sha = hashlib.sha256(src_p.read_bytes()).hexdigest()[:16]
                    if cur_sha != r['source_sha256']:
                        warnings.append(
                            f"symbols/matching.csv:{lineno}: {r['name']}: stale source_sha256 "
                            f"({r['source_sha256']} != {cur_sha} for {r['source']})"
                        )
    return errs, warnings


def run_self_test() -> int:
    cases = [
        ('clean', 'uint32_t f(uint32_t x) { /* goto volatile __asm */ return x + 1u; }\n', []),
        ('msc_ifdef', '#ifdef _MSC_VER\nint a = 1;\n#else\nint a = 2;\n#endif\n', []),
        ('macro_dw0', '#define M() do { f(); } while (0)\n', []),
        ('asm', 'void f(void) { __asm { nop } }\n', ['asm']),
        ('pragma', '#pragma optimize("", off)\nvoid f(void) {}\n', ['pragma']),
        ('noinline', '__declspec(noinline) void f(void) {}\n', ['noinline']),
        ('forceinline', '__forceinline void f(void) {}\n', ['forceinline']),
        ('volatile', 'void f(int *p) { *(volatile int *)p = 1; }\n', ['volatile']),
        ('mask', 'unsigned f(unsigned x) { return x & 0xffffffffu; }\n', ['mask']),
        ('permuter', 'typedef int perm_t;\n', ['permuter']),
        ('goto', 'void f(void) { goto end; end: return; }\n', ['goto']),
        ('do_while_0', 'void f(void) { do { } while (0); }\n', ['do-while-0']),
        ('same_arms', 'int f(int c) { if (c) { return 1; } else { return 1; } }\n', ['same-arms']),
        ('bad_ifdef', '#ifdef FAKE_SWITCH\nint x;\n#endif\n', ['ifdef']),
    ]
    with tempfile.TemporaryDirectory(prefix='twd_honest_') as tmp:
        root = Path(tmp)
        for label, src, want in cases:
            p = root / f'{label}.c'
            p.write_text(src, encoding='utf-8')
            got = scan_source(root, p, {})
            if got != want:
                print(f'honest self-test FAILED on {label}: want={want} got={got}', file=sys.stderr)
                return 1
    print(f'honest self-test: {len(cases)}/{len(cases)} cases passed')
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--root', default=DEFAULT_ROOT)
    ap.add_argument('--check-hashes', action='store_true', help='Warn on stale source_sha256 in symbols/matching.csv')
    ap.add_argument('--self-test', action='store_true', help='Run built-in detector checks on synthetic snippets')
    ap.add_argument('paths', nargs='*')
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    root = Path(args.root).resolve()
    allow, allow_errs = load_allowlist(root)
    for err in allow_errs:
        print(f'honest: {err}', file=sys.stderr)

    files: list[Path] = []
    if args.paths:
        for arg in args.paths:
            p = Path(arg)
            if not p.is_absolute():
                p = root / p
            if p.is_file():
                files.append(p)
            elif p.is_dir():
                files.extend(
                    sorted(f for f in p.rglob('*') if f.suffix in SOURCE_EXTS and 'tests' not in f.parts)
                )
    else:
        files = collect_default_files(root)

    bad = 0
    for f in files:
        reasons = scan_source(root, f, allow)
        if reasons:
            bad += 1
            try:
                rel = f.resolve().relative_to(root).as_posix()
            except ValueError:
                rel = str(f)
            print(f"honest: {rel}: {', '.join(reasons)}", file=sys.stderr)

    match_errs, hash_warns = check_matching_csv(root, args.check_hashes)
    for err in match_errs:
        print(f'honest: {err}', file=sys.stderr)
    for warn in hash_warns:
        print(f'honest-warn: {warn}')

    print(f'honest: scanned {len(files)} file(s), {bad} trick(s), {len(match_errs)} flag error(s)')
    return 1 if (allow_errs or bad or match_errs) else 0


if __name__ == '__main__':
    sys.exit(main())
