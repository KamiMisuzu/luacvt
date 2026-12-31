# 贪吃蛇辅助演示（Lua → LuaCvt → C + 图形）

用 **Lua 写蛇的自动寻路吃食物**（BFS），编译进 exe，由 **Win32 窗口**播放（默认约 **280ms/格**，比吃豆演示慢很多）。

## 图形演示（推荐）

```bat
bin\luacvt.exe build --project examples\snake_bot --entry main_gui.lua --host examples\snake_bot\host_gui.c -o out\snake_bot_gui.exe
out\snake_bot_gui.exe
```

| 按键 | 作用 |
|------|------|
| 空格 | 暂停 / 继续 |
| R | 重置 |
| `+` / `-` | 加快 / 减慢 |
| Esc | 退出 |

绿块是蛇身，亮绿是蛇头，红点是食物。

## 文本对拍（Lua 引擎 vs C 引擎 + AOT）

```bat
bin\luacvt.exe build --project examples\snake_bot --entry main.lua -o out\snake_ref.exe
bin\luacvt.exe build --project examples\snake_bot --entry main_host.lua --host examples\snake_bot\host.c -o out\snake_aot.exe
fc /b <(out\snake_ref.exe) <(out\snake_aot.exe)
```

PowerShell 下可把两份输出重定向到文件再 `fc`。

## 文件

- `bot.lua` — 自动玩逻辑（AOT 目标）
- `game.lua` / `game_core.h` — 规则（Lua 参考 / C 引擎）
- `host_gui.c` — 画图 + 慢速定时器