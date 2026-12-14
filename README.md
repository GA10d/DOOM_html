# DOOM → 单个 HTML 文件

把 id Software 公开的原版 `linuxdoom-1.10` 源码（位于 `DOOM-master/`）直接编译成 WebAssembly，
打包进一个约 **171 KB** 的 HTML 文件，用浏览器打开就能运行。

没有用 Emscripten 运行时：C 库、平台层和音乐合成器都是为这个移植专门写的精简版。
wasm 用 deflate 压缩后以 base64 内嵌，由浏览器自带的 `DecompressionStream` 解压。

| 部分 | 大小 |
|---|---|
| doom.wasm | 311,917 字节 |
| 压缩 + base64 后 | 168,316 字节 |
| 页面 HTML/CSS/JS | 约 6 KB |
| **dist/doom.html 合计** | **174,761 字节** |

## 使用

1. 打开 `dist/doom.html`。
2. 把 IWAD 拖进页面（或点击选择文件）：`doom1.wad`（共享版）、`doom.wad`、`doom2.wad`、Freedoom 都可以。
   PWAD 可以和 IWAD 一起拖进来。WAD 会缓存在 IndexedDB，下次打开直接进入游戏；想换 WAD 时再拖一个进来即可。
3. 存档和设置保存在 localStorage。

源码包里不含游戏数据，需要自备 WAD。

**操作**：WASD / 方向键移动，鼠标或 Ctrl 开火，E / 空格使用，Shift 跑，Esc 菜单。点击画面锁定鼠标。

**启动参数**写在网址后面，与原版命令行相同：

```
doom.html?-warp 1 3 -skill 4
```

## 构建

```
pip install ziglang
python build.py              # 生成 dist/doom.html（打开后拖入 WAD）
python build.py doom1.wad    # 另外生成 dist/doom1.html，WAD 内嵌其中
```

`build.py` 用 Zig 自带的 clang 并行编译各个 C 文件，再用 Zig 附带的 `wasm-ld` 链接（`-Oz`、
`--gc-sections`、`--stack-first`、1 MB 栈）。如果系统里有 `wasm-opt`（binaryen）或 Python 的
`zopfli` 模块，会自动用它们进一步压缩。

## 目录

| 路径 | 内容 |
|---|---|
| `DOOM-master/` | 原始源码，未改动 |
| `src/` | 引擎源码副本，做了少量修改（见下） |
| `src/i_web.c` | 系统、视频、输入和入口函数（`doom_start`、`doom_frame`） |
| `src/i_sound.c` | 音效混音器；MUS 音乐播放器，加一个读取 WAD 内 GENMIDI 乐器数据的双算子 FM 合成器 |
| `src/d_net.c` | 单人版的 tic 调度，不阻塞 |
| `src/libc/` | 独立的精简 libc：堆分配、字符串、printf、内存文件系统 |
| `web/shell.html` | 页面模板：画布、键盘、鼠标锁定、Web Audio、存储 |
| `web/imports.txt` | wasm 从页面导入的函数列表 |
| `build.py` | 构建脚本 |
| `dist/doom.html` | 构建结果 |

## 对引擎源码的修改

- `d_main.c`：原来的死循环主循环和阻塞的融屏过渡改成每个动画帧执行一步（`D_RunFrame`）；修了事件队列里的未定义行为。
- `d_net.c`：整个换成单人版本，去掉网络代码。
- `r_main.c`：去掉渲染过程中的 `NetUpdate` 调用。
- `m_misc.c`：配置文件解析不再依赖 `fscanf`；默认音效通道从 3 改为 8；字符串配置项的判断不再依赖指针数值。
- `g_game.c`：WASD 和 E 作为第二套按键绑定；可以播放 v1.9 的演示录像。
- `s_sound.c`、`doomdef.h`：去掉 Linux 声音服务器相关代码。
- `am_map.c`：补上隐式 `int` 声明。

## 状态

- 已验证：全部源码可编译链接；引擎在 wasm 中能启动到加载 WAD 这一步；页面能解压并加载内嵌的 wasm，没有报错。
- 尚未验证：实际游戏画面、输入、存档、音效和音乐，需要用真实 WAD 测试。

## 许可

DOOM 源码的许可见 `DOOM-master/LICENSE.TXT`。
