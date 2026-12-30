# LuaCvt

LuaCvt 是一个实验性转译器：把 Lua 5.4 源码转换成 C 源码，再链接运行时 `lcrt` 得到可执行文件。

当前定位是 **0.x 预览**。示例和 `--project` 多文件工程可以跑通，但它不是官方 Lua 5.4 的完整替代实现。词法、优先级、整数/浮点和部分运行语义按 Lua 5.4.7 对齐，对照说明见 [docs/lua-5.4.7.md](docs/lua-5.4.7.md)。

## 已支持

- 5.4 词法与语法：整数/浮点、位运算、`goto`、泛型 `for`、vararg、方法调用
- UTF-8 标识符（中文等非 ASCII 名字；这是扩展，官方 5.4 不接受）
- 闭包与 upvalue、`_ENV` / `_G`
- 元表：`__index`、`__newindex`、`__add` 等常用元方法
- `pcall` / `xpcall` / `error` / `assert`
- 协程：`create`、`resume`、`yield`、`status`、`running`、`wrap`、`close`
- 标准库主干：base、string、table、math、io、os、utf8、`package.preload`
- `os.time()` 与 `os.time{year=..., month=..., day=...}`
- 多文件工程：`--project` 把目录内 `.lua` 编进同一全局环境
- 宿主扩展：实现 `lcrt_host_init`，用 `lcrt_register` 注册 C 函数
- 保守式 GC 与 `collectgarbage`

## 已知限制

- `<const>` 可以解析，但赋值尚未按 Lua 5.4 禁止
- `debug.getlocal`、`debug.sethook`、`debug.gethook` 目前是空实现
- 没有 `package.loadlib`，也不能加载官方 Lua 的 C 模块
- 错误信息、GC 模型和官方 Lua 并不完全一致
- 生成程序若调用 `load`，或 `dofile` / `loadfile` / `require` 加载未编进工程的文件，运行时还需要本机有 `luacvt` 和 `clang`
- 协程、动态 `load` 以及部分 GC 栈扫描目前依赖 Windows API
- `--project` 只收集指定目录这一层的 `.lua`，不递归子目录

业务侧 C API 不写进转译器。原脚本如果调用了宿主注入的函数，需要在自己的 `host.c` 里注册同名实现。

## 环境

- Python 3
- clang 或 gcc，以及 clang++ 或 g++
- Windows 上当前回归和协程路径按 Win32 API 验证

官方 Lua 5.4.7 源码可放在 `third_party/lua-5.4.7`，仅作对照，不参与 LuaCvt 自身构建。

## 构建

```bash
python build.py
```

也可以用 CMake：

```bash
cmake -S . -B build-cmake
cmake --build build-cmake
```

`build.py` 会生成 `bin/luacvt`（Windows 上为 `bin/luacvt.exe`），并编译运行时对象。

## 使用

单文件：

```bash
bin/luacvt examples/lua54.lua -o out/lua54.c
clang -std=c99 -O2 -flto -I runtime/include -I runtime/src out/lua54.c runtime/src/lcrt.c runtime/src/lcrt_lib.c runtime/src/lcrt_pat.c runtime/src/lcrt_pack.c runtime/src/lcrt_host.c -o out/lua54.exe
out/lua54.exe
```

多文件工程：把同一套脚本放在一个目录，指定入口文件。生成的是一个 `.c` 和一个程序，不必为每个 Lua 文件单独做 DLL。

```bash
bin/luacvt --project examples/project --entry main.lua -o out/project.c
clang -std=c99 -O2 -flto -I runtime/include -I runtime/src out/project.c runtime/src/lcrt.c runtime/src/lcrt_lib.c runtime/src/lcrt_pat.c runtime/src/lcrt_pack.c runtime/src/lcrt_host.c -o out/project.exe
out/project.exe
```

工程内文件通过共享全局表协作。`dofile` / `loadfile` / `require` 会先查找已经编进程序的模块。

如果运行时还要加载未预编译的 `.lua`，可设置脚本目录：

```bash
set LUACVT_SCRIPTDIR=path\to\scripts
```

## 宿主 API

默认 `runtime/src/lcrt_host.c` 是空实现。链接时换成自己的 `host.c`：

```c
#include "lcrt.h"

static LcrtRet host_greet(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    return lcrt_ret1(lcrt_string(S, "ok"));
}

void lcrt_host_init(LcrtState* S) {
    lcrt_register(S, "host_greet", host_greet);
}
```

## 测试

先构建，再运行：

```bash
python build.py
python tests/run_tests.py
```

测试会转译 `examples/` 下的脚本和 `examples/project`，编译生成的 C，并核对标准输出是否与 `tests/expected/` 一致。

## 目录

见 [docs/architecture.md](docs/architecture.md)。

## 许可证

LuaCvt 使用 [MIT License](LICENSE)。

`third_party/lua-5.4.7` 若随仓库分发，遵循 Lua 官方 MIT 许可证，见该目录中的 `doc/readme.html`。
