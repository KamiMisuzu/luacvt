# LuaCvt 架构

LuaCvt 是 Windows 上的 Lua 5.4 AOT 编译器：Lua 源码 → C 源码 → exe / dll。生成的 C 依赖运行时 `lcrt` 表达动态类型、整数/浮点和表。官方实现对照见 [lua-5.4.7.md](lua-5.4.7.md)。

当前是实验性预览，完整支持范围和限制见仓库根目录的 README。

## 流水线

```
.lua 源码
   │
   ▼
Lexer          字符流 → Token
   │
   ▼
Parser         Token → AST
   │
   ▼
Sema           作用域、局部/全局绑定
   │
   ▼
TypeInfer      局部整数等类型信息，供代码生成选用快速路径
   │
   ▼
IR             结构化中间表示（便于 dump / 后续优化）
   │
   ▼
CodeGen        AST → C99
   │
   ▼
luacvt build   调用 clang/gcc，链接 lua54.dll（内含 lcrt 与 Lua C API），生成 exe 或 dll
```

## 目录

```
LuaCvt/
  include/luacvt/     编译器公共头文件
  src/                编译器实现与 CLI
  runtime/include/    生成 C 代码使用的运行时头
  runtime/src/        运行时实现
  examples/           示例 Lua
  tests/              回归脚本与期望输出
  docs/               设计说明
```

## 模块职责

| 模块 | 文件 | 职责 |
| --- | --- | --- |
| CLI | `src/main.cpp` | 解析参数，调用 Compiler；`build` 直接出原生程序 |
| Compiler | `compiler.*` | 串联各阶段；`--project` 递归收集 `.lua`；`build` 调用本机 C 编译器 |
| Lexer | `lexer.*` | Lua 记号，额外接受 UTF-8 标识符 |
| Parser | `parser.*` | 递归下降 + 表达式优先级 |
| AST | `ast.*` | 语法树与打印 |
| Sema | `sema.*` | 局部变量、全局名 |
| TypeInfer | `typeinfer.*` | 局部类型推断 |
| IR | `ir.*` | 结构化 IR 与 dump |
| CodeGen | `codegen.*` | 输出 C |
| Runtime | `runtime/` | `LcrtValue`、表、调用、标准库、GC |
| Lua C API | `runtime/src/lcrt_luaapi.c` | 把 `lua_State*` / `lua_*` 映射到 `lcrt`，供官方风格 C 模块使用 |
| Host | `runtime/src/lcrt_host.c` | 默认可替换的 `lcrt_host_init`，用于注册嵌入 API |

## 运行时模型

每个 Lua 值对应：

```c
typedef struct LcrtValue {
    LcrtType type; /* nil/bool/integer/float/string/table/function/thread */
    union {
        int b;
        long long i;
        double n;
        LcrtString* s;
        LcrtTable* t;
        LcrtClosure* f;
        LcrtThread* th;
    } as;
} LcrtValue;
```

- 局部变量 → C 局部 `LcrtValue`；可证明的整数/浮点局部会拆成 `long long` / `double`
- 全局变量 → `LcrtState` 全局表
- Lua 函数 → `static LcrtRet fn_xxx(...)`；参数和返回值都能证明为整数或浮点时，另生成 `_i` / `_f` 专用入口
- 表 → 顺序纯整数/纯浮点/纯字符串数组使用紧凑存储，其它情况仍用 `LcrtValue`
- `table.concat` → 按 Lua 5.4.7 `ltablib.c` / `luaL_Buffer` 算法接到 `lcrt`，AOT 代码可直接调用 `lcrt_table_concatv`
- 标准库 `table` → `runtime/src/lcrt_tablib.c` 移植官方 5.4.7 算法，直接操作 `LcrtTable`
- `lua_State` 兼容层只服务 C 模块的 `luaopen_xxx`，Lua 标准库不经过这层栈转发
- 运算 → `lcrt_add` / `lcrt_lt` / `lcrt_truthy` 等辅助函数
- 多文件工程 → 同一 `LcrtState`、同一全局表；`lcrt_register_module` 登记已编译模块

## 多文件与宿主

`--project` 递归把目录内每个 `.lua` 编进同一个 `.c`。模块名是相对路径。运行时 `dofile` / `loadfile` 先查 AOT 模块表，再回退到读源码并调用 LuaCvt。

业务侧 C API 一律走 `lcrt_host_init` / `lcrt_register`，不进入转译器内核。

官方风格 C 模块走另一条路：`runtime/include/lua.h` 提供 `lua_State*` 栈 API，实现在 `lcrt_luaapi.c`。`package.loadlib` / `require` 按 `luaopen_xxx(lua_State*)` 调用入口。Windows 上生成程序链接 `lua54.dll`，这样模块和主程序共用同一份运行时。
