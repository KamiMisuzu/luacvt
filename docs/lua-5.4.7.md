# 对照 Lua 5.4.7 源码

官方源码位于 `third_party/lua-5.4.7`，SHA-256：

`9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30`

## 官方编译路径

Lua 5.4.7 **没有独立 AST**。`luaY_parser` 一边按语法分析，一边经 `lcode.c` 生成寄存器字节码：

```
source → llex.c (llex) → lparser.c (statement/expr) → lcode.c → Proto 字节码 → lvm.c
```

关键文件：

| 文件 | 作用 |
| --- | --- |
| `llex.c` / `llex.h` | 记号：`TK_INT`/`TK_FLT`、`//`、`<<` `>>`、`::`、`&` `\|` `~` |
| `lparser.c` | 语句与 Pratt 优先级表（`priority[]`） |
| `lobject.h` | `TValue`：整数与浮点是 `LUA_TNUMBER` 的两个子类型 |
| `lopcodes.h` | 5.4 指令集，含 `OP_IDIV`、位运算、`OP_TFOR*`、`OP_TBC` |
| `lvm.c` | `luaV_idiv` / `luaV_mod` / `luaV_shiftl` |
| `ltable.c` | 表与数组部分 |

主函数是 vararg，上值 `_ENV`（`LUA_ENV`）。全局变量实际是 `_ENV.name`。

## 5.4.7 相对旧子集必须对齐的点

1. 数字分成 integer / float；`/` 永远是 float，`//` 向负无穷取整。
2. 位运算：`& | ~ << >>`，一元 `~`。
3. 语法：`goto` / `::label::`、泛型 `for`、vararg `...`、方法调用 `:`、局部属性 `<const>` `<close>`。
4. 运算符优先级以 `lparser.c` 的 `priority[]` 为准：`or < and < 比较 < | < ~ < & < <<>> < .. < +- < */%/// < 一元 < ^`。
5. 字符串：长括号 `[=*[ ]=*]`，转义 `\xHH` `\u{...}` `\z` `\ddd`。

## LuaCvt 的对应做法

LuaCvt 仍走 AST，因为目标是 C 源码而不是字节码：

```
Lua 5.4.7 源码 → Lexer(对齐 llex) → Parser(对齐 lparser 语法/优先级)
  → Sema → C CodeGen → lcrt（对齐 5.4 的整数/浮点与运算）
```

`lcrt` 用 `LCRT_INTEGER` / `LCRT_FLOAT` 对应 5.4 的两种 number 子类型。调用约定改为多返回值，以支持 `pairs`/`ipairs` 与泛型 `for`。
