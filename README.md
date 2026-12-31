# LuaCvt

LuaCvt 是 Windows 上的 Lua 5.4 AOT 编译器。它把 Lua 源码编译成 C，再生成 exe 或 dll，并提供可嵌入运行时 `lcrt`。

当前定位是 **0.x 预览**。示例和多文件工程可以跑通，但它还不是官方 Lua 5.4 的完整替代实现。词法、优先级、整数/浮点和部分运行语义按 Lua 5.4 对齐；对照用的官方源码是 5.4.7，说明见 [docs/lua-5.4.7.md](docs/lua-5.4.7.md)。

## 已支持

- 5.4 词法与语法：整数/浮点、位运算、`goto`、泛型 `for`、vararg、方法调用
- UTF-8 标识符（中文等非 ASCII 名字；这是扩展，官方 5.4 不接受）
- 闭包与 upvalue、`_ENV` / `_G`
- 元表：`__index`、`__newindex`、`__add` 等常用元方法
- `pcall` / `xpcall` / `error` / `assert`
- 协程：`create`、`resume`、`yield`、`status`、`running`、`wrap`、`close`
- 标准库主干：base、string、table、math、io、os、utf8、`package.preload`
- `os.time()` 与 `os.time{year=..., month=..., day=...}`
- 多文件工程：`--project` 递归收集目录内 `.lua`，编进同一全局环境
- 一条命令生成 exe / dll：`luacvt build`
- 宿主扩展：实现 `lcrt_host_init`，用 `lcrt_register` 注册 C 函数
- `<const>`、数值 `for` 控制变量和 `<const>` 参数不可再赋值
- `debug.traceback`、`debug.getinfo`、`debug.sethook` / `debug.gethook`
- `package.loadlib` 与按 `package.cpath` 加载 Windows DLL
- 官方 Lua 5.4 C API 兼容层：`lua.h` / `lauxlib.h` / `lualib.h`，可加载按 `luaopen_xxx(lua_State*)` 编写的 C 模块
- userdata，宿主可用 `lcrt_newuserdata` 把 C 对象交给 Lua
- `load` 在运行时解释执行，普通动态代码不再依赖现场 clang
- 保守式 GC 与 `collectgarbage`
- 整数/浮点局部变量拆箱，以及可证明数值函数的专用调用入口
- 顺序纯整数/纯浮点/纯字符串表数组的紧凑存储
- `table` 库按官方 Lua 5.4.7 `ltablib.c` 算法移植到 `lcrt`（`concat` 使用 `luaL_Buffer` 增长策略，`sort` 使用官方快速排序）
- 官方 Lua 5.4 C API 兼容层用于加载 `luaopen_xxx(lua_State*)` 模块

## 已知限制

- `debug.getlocal` 仍是空实现；AOT 函数的局部变量名不会保留下来
- `package.loadlib` / `require` 按官方 Lua 5.4 C API 调用 `luaopen_xxx(lua_State*)`；生成程序依赖旁边的 `lua54.dll`
- 预编译官方模块还要求它们链接的是本项目提供的 `lua54.dll`，不是另一份官方 Lua 运行时
- C API 已覆盖模块常用接口；`lua_dump`、从 C 侧 `yield`/`resume`、以及 `debug.getlocal` 仍是简化实现
- 错误信息、GC 模型和官方 Lua 并不完全一致
- `dofile` / `loadfile` / `require` 加载未编进工程的文件时，改为运行时解释执行
- 当前优先保证 Windows；协程、动态 `load` 以及部分 GC 栈扫描依赖 Win32 API

业务侧 C API 不写进转译器。原脚本如果调用了宿主注入的函数，需要在自己的 `host.c` 里注册同名实现。

## 环境

- Python 3
- clang 或 gcc，以及 clang++ 或 g++
- Windows

官方 Lua 5.4.7 源码可放在 `third_party/lua-5.4.7`，仅作对照，不参与 LuaCvt 自身构建。

## 构建工具链

```bash
python build.py
```

也可以用 CMake：

```bash
cmake -S . -B build-cmake
cmake --build build-cmake
```

`build.py` 会生成 `bin/luacvt.exe`。

## 使用

单文件直接生成程序：

```bash
bin/luacvt.exe build examples/hello.lua -o out/hello.exe
out/hello.exe
```

多文件工程：

```bash
bin/luacvt.exe build --project examples/project --entry main.lua -o out/project.exe
out/project.exe
```

贪吃蛇辅助演示（Lua 算法 → AOT + Win32 慢速播放，推荐）见 [examples/snake_bot/README.md](examples/snake_bot/README.md)。吃豆示例见 [examples/bean_bot/README.md](examples/bean_bot/README.md)。

生成 dll：

```bash
bin/luacvt.exe build examples/hello.lua --dll -o out/hello.dll
```

如果只想看中间 C 代码：

```bash
bin/luacvt.exe examples/hello.lua -o out/hello.c
```

`--keep-c` 会在 `build` 时保留生成的 `.c`。`--host host.c` 用来替换默认宿主实现。`--cc` 可指定 C 编译器。运行时目录默认从 `luacvt.exe` 向上查找，也可以设置 `LUACVT_ROOT`。

工程内文件通过共享全局表协作。`dofile` / `loadfile` / `require` 会先查找已经编进程序的模块。子目录里的模块名使用相对路径，例如 `lib/util.lua`。

如果运行时还要加载未预编译的 `.lua`，可设置脚本目录：

```bash
set LUACVT_SCRIPTDIR=path\to\scripts
```

## Lua C 模块

`luacvt build` 会生成并链接 `lua54.dll`，同时把这份 DLL 放到输出程序旁边。按官方 Lua 5.4 C API 编写的模块可以这样编译：

```bash
clang -std=c99 -shared -I runtime/include mymod.c bin/liblua54.a -o mymod.dll
```

模块入口仍是 `int luaopen_mymod(lua_State* L)`。Lua 侧用 `require("mymod")` 或 `package.loadlib` 加载。模块必须链接本项目的 `lua54.dll`，不能直接挂到另一份官方 Lua 运行时上。

## 宿主 API

默认 `runtime/src/lcrt_host.c` 是空实现。构建时换成自己的 `host.c`：

```bash
bin/luacvt.exe build examples/hello.lua --host host.c -o out/hello.exe
```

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

测试会用 `luacvt build` 编译 `examples/` 下的脚本和 `examples/project`，并核对标准输出是否与 `tests/expected/` 一致。若存在 `third_party/lua547.exe`，还会把部分示例和官方 Lua 5.4.7 的输出对拍。

## 目录

见 [docs/architecture.md](docs/architecture.md)。

## 许可证

LuaCvt 使用 [MIT License](LICENSE)。

`third_party/lua-5.4.7` 若随仓库分发，遵循 Lua 官方 MIT 许可证，见该目录中的 `doc/readme.html`。
