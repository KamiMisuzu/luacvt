# 吃豆辅助演示（Lua 算法 → LuaCvt → C 接入）

用 **Lua 写自动吃豆辅助**（BFS 找最近豆子），再用 **LuaCvt 编成 C** 接到游戏里，轨迹与纯 Lua 参考版一致。

## 结构

| 文件 | 作用 |
|------|------|
| `bot.lua` | **辅助算法**（演示主角），只调用 `game_*` API |
| `game.lua` | 纯 Lua 迷你地图引擎（参考实现） |
| `host.c` | 同一套 `game_*` API 的 **C 引擎**（真实接入点） |
| `runner.lua` | 自动循环：`bot_choose_dir` → `game_step` |
| `main.lua` | 全 Lua：`game.lua` + runner |
| `main_host.lua` | 引擎在 C：仅 runner + bot 进 AOT |
| `main_gui.lua` + `host_gui.c` | **Win32 图形窗口**，每帧调用 AOT 后的 `bot_choose_dir` |
| `main_vis.lua` | 控制台 ASCII 动画（全 Lua，可用官方 `lua` 先预览） |

## 图形化演示（推荐）

```bat
bin\luacvt.exe build --project examples\bean_bot --entry main_gui.lua --host examples\bean_bot\host_gui.c -o out\bean_bot_gui.exe
out\bean_bot_gui.exe
```

窗口里黄色圆点是玩家，小圆点是豆，深蓝是墙。底部状态栏显示步数与剩余豆子。

- **空格**：暂停 / 继续自动吃豆  
- **R**：重置关卡  
- **Esc**：退出  

算法仍是 `bot.lua` 经 LuaCvt 编成 C；窗口与地图在 `host_gui.c`。

控制台简略动画（不一定要 AOT）：

```bat
third_party\lua547.exe examples\bean_bot\main_vis.lua
```

或 `luacvt build --entry main_vis.lua` 生成带 ASCII 刷新的 exe。

## 构建与对比

在项目根目录：

```bat
bin\luacvt.exe build --project examples\bean_bot --entry main.lua -o out\bean_bot_ref.exe
out\bean_bot_ref.exe > out\bean_ref.txt

bin\luacvt.exe build --project examples\bean_bot --entry main_host.lua --host examples\bean_bot\host.c -o out\bean_bot_aot.exe
out\bean_bot_aot.exe > out\bean_aot.txt

fc out\bean_ref.txt out\bean_aot.txt
```

`fc` 无差异即说明：** Lua 写的辅助逻辑编成 C 后，接到 C 游戏引擎，效果与全 Lua 版相同。**

若有 `third_party\lua547.exe`，也可对拍参考：

```bat
cd examples\bean_bot
..\..\third_party\lua547.exe main.lua > ..\..\out\bean_lua54.txt
```

## 演示话术（简）

1. `bot.lua`：在 Lua 里迭代算法，改完即跑 `main.lua` 看路线。
2. `luacvt build ... main_host.lua --host host.c`：算法进原生代码，由 `host.c` 提供地图与步进。
3. 两份输出逐步一致 → Lua 辅助可无损替换为 AOT C。