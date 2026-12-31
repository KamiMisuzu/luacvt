#!/usr/bin/env python3
"""Build LuaCvt without requiring CMake."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / "build"
BIN = ROOT / "bin"


def find_compiler(names: list[str]) -> str | None:
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    return None


def run(cmd: list[str]) -> None:
    print("+", " ".join(cmd))
    subprocess.check_call(cmd, cwd=ROOT)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build LuaCvt")
    parser.add_argument("--clean", action="store_true")
    args = parser.parse_args()

    if args.clean and BUILD.exists():
        shutil.rmtree(BUILD)
    if args.clean and BIN.exists():
        shutil.rmtree(BIN)

    cxx = find_compiler(["clang++", "g++", "c++"])
    cc = find_compiler(["clang", "gcc", "cc"])
    if not cxx or not cc:
        print("Need clang++/g++ and clang/gcc on PATH.", file=sys.stderr)
        return 1

    BUILD.mkdir(exist_ok=True)
    BIN.mkdir(exist_ok=True)

    cxx_sources = [
        ROOT / "src" / "main.cpp",
        ROOT / "src" / "compiler.cpp",
        ROOT / "src" / "lexer.cpp",
        ROOT / "src" / "parser.cpp",
        ROOT / "src" / "ast.cpp",
        ROOT / "src" / "sema.cpp",
        ROOT / "src" / "typeinfer.cpp",
        ROOT / "src" / "ir.cpp",
        ROOT / "src" / "codegen.cpp",
    ]
    cxx_objects = []
    for src in cxx_sources:
        obj = BUILD / (src.stem + ".o")
        run([
            cxx, "-std=c++17", "-O0", "-g", "-Wall", "-Wextra",
            "-I", str(ROOT / "include"),
            "-I", str(ROOT / "runtime" / "include"),
            "-c", str(src), "-o", str(obj),
        ])
        cxx_objects.append(obj)

    rt_objs = []
    for src_name in ("lcrt.c", "lcrt_lib.c", "lcrt_tablib.c", "lcrt_pat.c", "lcrt_pack.c", "lcrt_eval.c", "lcrt_host.c"):
        obj = BUILD / (Path(src_name).stem + ".o")
        run([
            cc, "-std=c99", "-O0", "-g", "-Wall", "-Wextra",
            "-I", str(ROOT / "runtime" / "include"),
            "-I", str(ROOT / "runtime" / "src"),
            "-c", str(ROOT / "runtime" / "src" / src_name),
            "-o", str(obj),
        ])
        rt_objs.append(obj)

    exe = BIN / ("luacvt.exe" if os.name == "nt" else "luacvt")
    run([cxx, "-o", str(exe), *[str(p) for p in cxx_objects]])
    print(f"built {exe}")
    print("runtime objects", ", ".join(str(p) for p in rt_objs))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
