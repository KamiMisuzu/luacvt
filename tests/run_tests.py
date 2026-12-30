#!/usr/bin/env python3
"""Compile examples with LuaCvt, then compile and run the generated C."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "bin" / ("luacvt.exe" if os.name == "nt" else "luacvt")
OUT = ROOT / "out"
EXPECTED = ROOT / "tests" / "expected"


def run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    print("+", " ".join(cmd))
    return subprocess.run(cmd, cwd=ROOT, check=True, text=True, capture_output=True)


def normalize_output(text: str) -> str:
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    root = str(ROOT)
    for prefix in (root + "\\", root + "/", root):
        text = text.replace(prefix, "")
    return text.replace("\\", "/")


def check_output(name: str, actual: str) -> None:
    expected_path = EXPECTED / (name + ".txt")
    if not expected_path.exists():
        raise AssertionError(f"missing expected output: {expected_path}")
    expected = normalize_output(expected_path.read_text(encoding="utf-8"))
    got = normalize_output(actual)
    if got != expected:
        raise AssertionError(
            f"output mismatch for {name}\n--- expected ---\n{expected}--- actual ---\n{got}"
        )


def compile_generated(cc: str, c_path: Path, exe: Path) -> None:
    run([
        cc, "-std=c99", "-O2", "-flto",
        "-I", str(ROOT / "runtime" / "include"),
        "-I", str(ROOT / "runtime" / "src"),
        str(c_path),
        str(ROOT / "runtime" / "src" / "lcrt.c"),
        str(ROOT / "runtime" / "src" / "lcrt_lib.c"),
        str(ROOT / "runtime" / "src" / "lcrt_pat.c"),
        str(ROOT / "runtime" / "src" / "lcrt_pack.c"),
        str(ROOT / "runtime" / "src" / "lcrt_host.c"),
        "-o", str(exe),
    ])


def main() -> int:
    if not BIN.exists():
        print("Build first: python build.py", file=sys.stderr)
        return 1

    cc = shutil.which("clang") or shutil.which("gcc")
    if not cc:
        print("Need clang or gcc to compile generated C.", file=sys.stderr)
        return 1

    OUT.mkdir(exist_ok=True)
    examples = sorted((ROOT / "examples").glob("*.lua"))
    failed = 0
    for lua in examples:
        c_path = OUT / (lua.stem + ".c")
        exe = OUT / (lua.stem + (".exe" if os.name == "nt" else ""))
        try:
            run([str(BIN), str(lua), "-o", str(c_path)])
            compile_generated(cc, c_path, exe)
            result = run([str(exe)])
            print(result.stdout, end="")
            check_output(lua.stem, result.stdout)
            print(f"[ok] {lua.name}")
        except (subprocess.CalledProcessError, AssertionError) as exc:
            failed += 1
            print(f"[fail] {lua.name}")
            if isinstance(exc, subprocess.CalledProcessError):
                print(exc.stdout)
                print(exc.stderr)
            else:
                print(exc)

    project_c = OUT / "project.c"
    project_exe = OUT / ("project.exe" if os.name == "nt" else "project")
    try:
        run([str(BIN), "--project", str(ROOT / "examples" / "project"), "--entry", "main.lua", "-o", str(project_c)])
        compile_generated(cc, project_c, project_exe)
        result = run([str(project_exe)])
        print(result.stdout, end="")
        check_output("project", result.stdout)
        print("[ok] project")
    except (subprocess.CalledProcessError, AssertionError) as exc:
        failed += 1
        print("[fail] project")
        if isinstance(exc, subprocess.CalledProcessError):
            print(exc.stdout)
            print(exc.stderr)
        else:
            print(exc)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
