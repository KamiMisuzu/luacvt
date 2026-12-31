#!/usr/bin/env python3
"""Build examples with LuaCvt and check program output."""

from __future__ import annotations

import os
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


def main() -> int:
    if not BIN.exists():
        print("Build first: python build.py", file=sys.stderr)
        return 1

    OUT.mkdir(exist_ok=True)
    examples = sorted((ROOT / "examples").glob("*.lua"))
    failed = 0
    for lua in examples:
        exe = OUT / (lua.stem + (".exe" if os.name == "nt" else ""))
        try:
            run([str(BIN), "build", str(lua), "-o", str(exe)])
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

    try:
        bad = subprocess.run(
            [str(BIN), str(ROOT / "tests" / "const_assign.lua"), "-o", str(OUT / "const_assign.c")],
            cwd=ROOT, text=True, capture_output=True,
        )
        if bad.returncode == 0:
            raise AssertionError("const assignment should fail to compile")
        bad_param = subprocess.run(
            [str(BIN), str(ROOT / "tests" / "const_param.lua"), "-o", str(OUT / "const_param.c")],
            cwd=ROOT, text=True, capture_output=True,
        )
        if bad_param.returncode == 0:
            raise AssertionError("const parameter assignment should fail to compile")
        print("[ok] const_assign.lua")
    except AssertionError as exc:
        failed += 1
        print("[fail] const_assign.lua")
        print(exc)

    userdata_exe = OUT / ("userdata.exe" if os.name == "nt" else "userdata")
    try:
        run([
            str(BIN), "build", str(ROOT / "tests" / "userdata.lua"),
            "--host", str(ROOT / "tests" / "userdata_host.c"),
            "-o", str(userdata_exe),
        ])
        result = run([str(userdata_exe)])
        print(result.stdout, end="")
        check_output("userdata", result.stdout)
        print("[ok] userdata.lua")
    except (subprocess.CalledProcessError, AssertionError) as exc:
        failed += 1
        print("[fail] userdata.lua")
        if isinstance(exc, subprocess.CalledProcessError):
            print(exc.stdout)
            print(exc.stderr)
        else:
            print(exc)

    lua = ROOT / "third_party" / "lua547.exe"
    if lua.exists():
        for name in ("hello.lua", "lua54.lua", "fib.lua", "const.lua", "full.lua"):
            try:
                official = run([str(lua), str(ROOT / "examples" / name)])
                built = run([str(OUT / (Path(name).stem + (".exe" if os.name == "nt" else "")))])
                if normalize_output(official.stdout) != normalize_output(built.stdout):
                    raise AssertionError(
                        f"compat mismatch for {name}\n--- lua ---\n{official.stdout}--- luacvt ---\n{built.stdout}"
                    )
                print(f"[ok] compat {name}")
            except (subprocess.CalledProcessError, AssertionError) as exc:
                failed += 1
                print(f"[fail] compat {name}")
                if isinstance(exc, subprocess.CalledProcessError):
                    print(exc.stdout)
                    print(exc.stderr)
                else:
                    print(exc)

        native_dll = ROOT / "luacapi.dll"
    try:
        cc = __import__("shutil").which("clang") or __import__("shutil").which("gcc")
        if not cc:
            raise AssertionError("need clang or gcc to build native module")
        lua_lib = ROOT / "bin" / "liblua54.a"
        if not lua_lib.exists():
            run([str(BIN), "build", str(ROOT / "examples" / "hello.lua"), "-o", str(OUT / "hello.exe")])
        run([
            cc, "-std=c99", "-shared",
            "-I", str(ROOT / "runtime" / "include"),
            str(ROOT / "tests" / "native_mod.c"),
            str(lua_lib),
            "-o", str(native_dll),
        ])
        loadlib_lua = OUT / "loadlib.lua"
        loadlib_lua.write_text(
            "local m = require('luacapi')\n"
            "print(m.add(20, 22))\n"
            "print(m.greet('world'))\n"
            "print(m.eval('return 7 * 6'))\n"
            "local light, same = m.kind()\n"
            "print(light, same)\n",
            encoding="utf-8",
        )
        loadlib_exe = OUT / ("loadlib.exe" if os.name == "nt" else "loadlib")
        run([str(BIN), "build", str(loadlib_lua), "-o", str(loadlib_exe)])
        result = run([str(loadlib_exe)])
        print(result.stdout, end="")
        expected = "42\nhello world\n42\ntrue\ttrue\n"
        if result.stdout.replace("\r\n", "\n") != expected:
            raise AssertionError("loadlib/require output mismatch")
        print("[ok] loadlib")
    except (subprocess.CalledProcessError, AssertionError) as exc:
        failed += 1
        print("[fail] loadlib")
        if isinstance(exc, subprocess.CalledProcessError):
            print(exc.stdout)
            print(exc.stderr)
        else:
            print(exc)
    finally:
        if native_dll.exists():
            native_dll.unlink()

    project_exe = OUT / ("project.exe" if os.name == "nt" else "project")
    try:
        run([
            str(BIN), "build", "--project", str(ROOT / "examples" / "project"),
            "--entry", "main.lua", "-o", str(project_exe),
        ])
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

    bean_bot = ROOT / "examples" / "bean_bot"
    bean_ref = OUT / ("bean_bot_ref.exe" if os.name == "nt" else "bean_bot_ref")
    bean_aot = OUT / ("bean_bot_aot.exe" if os.name == "nt" else "bean_bot_aot")
    try:
        run([
            str(BIN), "build", "--project", str(bean_bot),
            "--entry", "main.lua", "-o", str(bean_ref),
        ])
        result = run([str(bean_ref)])
        print(result.stdout, end="")
        check_output("bean_bot", result.stdout)
        run([
            str(BIN), "build", "--project", str(bean_bot),
            "--entry", "main_host.lua", "--host", str(bean_bot / "host.c"),
            "-o", str(bean_aot),
        ])
        aot = run([str(bean_aot)])
        if normalize_output(result.stdout) != normalize_output(aot.stdout):
            raise AssertionError("bean_bot ref vs host+AOT output mismatch")
        print("[ok] bean_bot")
    except (subprocess.CalledProcessError, AssertionError) as exc:
        failed += 1
        print("[fail] bean_bot")
        if isinstance(exc, subprocess.CalledProcessError):
            print(exc.stdout)
            print(exc.stderr)
        else:
            print(exc)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
