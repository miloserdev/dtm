# DTM — Dynamic Tiling Manager（动态平铺管理器）

[English](README_EN.md) | **简体中文**

DTM 是一个用 C11 编写的、以键盘驱动的 Linux 平铺终端模拟器。布局模型取自
Tilix（分屏与标签页），控制台控制模型取自 dwm（Super 键 tag、`MOD+Shift+N`
把客户端移到其他桌面），模态快捷键取自 Zellij，配置风格取自 Alacritty——
另外还提供：内嵌 Chromium（CEF）浏览器、图片查看器、启动问候动画，并且可以在
没有显示服务器的情况下直接渲染到 DRM/KMS 或 framebuffer。

演示视频：docs/media/dtm-demo.mp4（bashtop + 内嵌浏览器）

## 截图

| 问候界面 | 终端（bashtop） | 内嵌浏览器 |
|---|---|---|
| ![greeting](media/greeting.png) | ![bashtop](media/bashtop.png) | ![browser](media/browser.png) |

演示视频：[greeting-demo.mp4](media/greeting-demo.mp4) ·
[dtm-demo.mp4](media/dtm-demo.mp4)

## 特性

- **面板与标签页**：二叉分割树、水平/垂直分屏、缩放、焦点切换，以及把面板
  移动到其他标签页（`tab.send`）。
- **dwm 风格控制台模式**：当 DTM 独占 VT 时，Super+键 提供 tag/桌面工作流
  （Super+1..9 选择，Super+Shift+1..9 移动）。
- **模态快捷键**：类似 Zellij 的 `pane`、`tab`、`resize`、`scroll` 模式，
  外加命令面板。
- **通用面板提供者**：`terminal`、`cef`（内嵌 Chromium，离屏渲染）、
  `browser`（旧版 CDP 实现）、`picture`/`image`（PNG 查看器）、`dummy`、
  `greeting`。
- **CEF 浏览器面板**：地址栏、后退/前进/刷新、`window.open` 弹出窗口会在
  浏览器旁新开一个面板；支持代理、User-Agent、滚轮参数调整。浏览器运行在
  独立线程——页面卡死不会拖死终端。
- **主题**：内置 VSCode 深色/浅色主题、逐色覆盖、配置热重载、发光效果、
  背景模糊（KDE Wayland）、光标闪烁/平滑/拖尾。
- **问候界面**：启动时渲染动画 GIF，任意按键后消失。旧版 `.aascii`
  动画仍然支持（已废弃）。
- **后端**：SDL3（Wayland/X11）、直接 KMS/DRM、framebuffer——同一个二进制。
- **录制**：`CTERM_RECORD=out.mp4` 录制应用自身的画面。
- **稳健输入**：libinput + poll 多路复用键盘/指针/DRM 事件、指针移动合并、
  不会卡住的按键连发。

## 依赖

仅支持 Linux。构建工具：CMake ≥ 3.20、C11 编译器、pkg-config。

必需库（pkg-config 名称）：

| 库 | Arch 包 | 用途 |
|---|---|---|
| `sdl3` | `sdl3` | 窗口（Wayland/X11）与渲染 |
| `freetype2` | `freetype2` | 字形光栅化 |
| `fontconfig` | `fontconfig` | 系统字体查找 |
| `libcjson` | `cjson` | 配置解析 |
| `libpng` | `libpng` | 图片面板 |
| `libjpeg` | `libjpeg` | 图片面板 |
| `xkbcommon` | `libxkbcommon` | 键盘映射 |
| `libinput`, `libudev` | `libinput`, `systemd-libs` | 控制台输入 |
| `threads` | glibc | 浏览器线程 |

可选：

| 库 | Arch 包 | 启用功能 |
|---|---|---|
| `libdrm` | `libdrm` | 直接 KMS/DRM 后端（`--backend dri`） |
| `wayland-client` | `wayland` | KDE 背景模糊 |
| `giflib` | `giflib`（无 .pc，头文件 + `libgif`） | 问候 GIF 与 `gif2aascii` |

仓库内自带：CEF C API 头文件（`third_party/cef/include`）与
`args_dispatcher`（`third_party/args_dispatcher`）。

## 构建

```bash
cmake -S . -B build
cmake --build build -j
# 二进制：build/dtm
```

运行测试：

```bash
cd build && ctest
```

## CEF 浏览器配置（可选）

Chromium 不随仓库分发。把标准 CEF 二进制发行包放到 `cef/`
（位于二进制旁边或仓库根目录）：

```
cef/
  libcef.so
  icudtl.dat
  *.pak, *.bin
  locales/
```

路径可通过 `cef.library` / `cef.resources`（见下文）或
`CTERM_CEF_ROOT`、`CTERM_CEF_LIBRARY`、`CTERM_CEF_RESOURCES` 指定。
子进程默认不加沙箱；若已配置好 `chrome-sandbox`，可设
`CTERM_CEF_SANDBOX=1`。库缺失时 `cef:` 面板会显示错误，DTM 其余部分不受影响。

## 运行

### 桌面环境（Wayland 或 X11）

```bash
./build/dtm                     # auto -> SDL3
./build/dtm -b wayland          # 强制驱动（sdl|x11|wayland）
./build/dtm -c my-config.json   # 指定配置文件
```

### 纯 TTY（无显示服务器）

```bash
sudo ./build/dtm -b dri         # KMS/DRM，需要 VT + DRM master
./build/dtm -b fb               # /dev/fb0 回退
sudo ./build/dtm --list-displays
sudo ./build/dtm -b dri -d DP-1 -m 2560x1440@144
```

libinput 需要访问 seat0 设备（`input` 用户组，或本地登录时 logind 授予的
uaccess）；DRM master 需要 DTM 运行在活动 VT 上。退出时会恢复 VT
（`KD_TEXT`）并还原保存的 CRTC 模式。

### 后端

| 名称 | 别名 | 说明 |
|---|---|---|
| `auto` | | 设置了 `WAYLAND_DISPLAY`/`DISPLAY` 时用 SDL3；否则若有可访问的 `/dev/dri/card*` 用 DRM；再否则 fbdev |
| `sdl` | `x11`、`wayland`、`kmsdrm` | SDL3 窗口（驱动由 SDL 选择） |
| `dri` | `drm` | 直接 KMS/DRM（dumb buffer + page flip） |
| `fb` | `fbdev` | `/dev/fb0` |

### 命令行参数

| 参数 | 说明 |
|---|---|
| `-c, --config PATH` | 配置文件 |
| `-b, --backend NAME` | `auto`、`sdl`、`x11`、`wayland`、`kmsdrm`、`dri`、`fb` |
| `-d, --display NAME` | DRM 连接器（`DP-1`、`eDP-1`、…、`auto`） |
| `-D, --device PATH` | DRM 卡（`/dev/dri/cardN`）或 framebuffer 路径 |
| `-m, --mode MODE` | `preferred`、`max` 或 `WxH[@R]` |
| `-s, --scale VALUE` | fb/dri 输出的界面/字体缩放（0.5–4） |
| `--list-displays` | 列出 DRM 连接器与模式 |
| `-h, --help` | 用法 |

## 配置

JSON 格式，文件变化时自动热重载。查找顺序：

1. `$CTERM_CONFIG`
2. `$XDG_CONFIG_HOME/cterm/cterm.json`
3. `~/.config/cterm/cterm.json`
4. `configs/cterm.json`（仓库示例）

文件名与路径沿用历史上的 `cterm` 命名。完整示例见
[`configs/cterm.json`](../configs/cterm.json)。

### 顶层

| 键 | 默认值 | 说明 |
|---|---|---|
| `backend` | `auto` | 见后端表 |
| `shell` | `$SHELL` | 终端面板命令；为空时用 `$SHELL`，再回退 `/bin/sh` |
| `term` | `xterm-256color` | 子进程的 `TERM` |
| `scrollback` | `10000` | 每个终端面板的回滚行数 |
| `greeting` | `false` | 启动时显示问候界面 |
| `greeting_gif` | `assets/greeting.gif` | 问候界面的动画 GIF |
| `greeting_art` | `""` | 旧版 `.aascii` 动画（已废弃） |
| `greeting_speed` | `10` | 旧版 `.aascii` 速度（帧/秒） |

### `cef`

| 键 | 默认值 | 说明 |
|---|---|---|
| `root` | `./cef` | CEF 发行包根目录 |
| `library` | `cef/libcef.so` | `libcef.so` 路径 |
| `resources` | `cef` | 资源目录（`.pak`、`icudtl.dat`、`locales/`） |
| `toolbar` | `true` | 地址/后退/前进工具栏 |
| `toolbar_height` | `30` | 工具栏高度（px） |
| `popup_panes` | `true` | `window.open` 在浏览器旁开面板 |
| `mouse_wheel_reverse` | `false` | 反转滚轮方向 |
| `mouse_wheel_step` | `20` | 每行滚轮滚动像素 |
| `homepage` | `""` | 无 URL 的 cef 面板首页 |
| `user_agent` | `""` | 覆盖 User-Agent |
| `proxy` | `""` | 例如 `socks5://127.0.0.1:9050` |
| `log_severity` | `warning` | `verbose`、`info`、`warning`、`error`、`disable` |
| `cache_path` | `""` | Chromium 缓存目录；空 = `/tmp/cterm-cef-<pid>` |
| `background` | `#ffffff` | 页面背景色 |

### `display`（DRM/fbdev）

| 键 | 默认值 | 说明 |
|---|---|---|
| `device` | `auto` | `/dev/dri/cardN` |
| `connector` | `auto` | `DP-1`、`eDP-1`、… |
| `mode` | `preferred` | `preferred`、`max`、`WxH[@R]` |
| `scale` | `1` | 界面/字体缩放 |

### `window`

| 键 | 默认值 | 说明 |
|---|---|---|
| `width`, `height` | `1200`, `760` | 初始大小 |
| `title` | `DTM` | 窗口标题 |
| `decorations` | `true` | 窗口装饰 |
| `opacity` | `1.0` | 整窗不透明度 |
| `padding`, `gap` | `8`, `2` | 外边距 / 面板间距 |
| `border_width` | `2` | 面板边框 |
| `tab_bar_height`, `status_bar_height` | `30`, `24` | 栏高度 |
| `tab_width` | `240` | 首选标签宽度 |
| `tab_marquee` | `true` | 长标题滚动 |
| `show_tab_bar`, `show_status_bar`, `show_view_names` | `true` | 界面可见性 |
| `view_name_align` | `center` | `left`、`center`、`right` |
| `status_animation` | `true` | 状态文字动画 |

### `terminal` / `ui`（字体）

| 键 | 说明 |
|---|---|
| `font.family` | 字体族（fontconfig 模式） |
| `font.size` | 字号（px） |
| `font.line_height` | 行高倍数 |
| `font.weight` | 100–900 |

`terminal` 影响面板文本；`ui` 影响栏、命令面板与视图名称。

### `theme`、`colors`、`effects`

| 键 | 说明 |
|---|---|
| `theme.dark`, `theme.light` | 主题 JSON 路径 |
| `theme.min_contrast` | 解析颜色的最小对比度 |
| `theme.active` | `dark` 或 `light` |
| `colors.background`、`.foreground`、`.cursor`、`.selection`、`.tabbar_background`、`.border`、`.border_active`、`.palette` | 颜色覆盖（hex `#rrggbb[aa]`，palette 为 16 色） |
| `effects.glow`、`effects.glow_radius` | 光标/边框光晕 |
| `effects.blur` | 窗口背后的合成器模糊 |
| `effects.cursor_blink`、`.cursor_blink_rate`、`.cursor_smooth`、`.cursor_trail` | 光标动画 |

### `keybindings` / `tty_keybindings`

对象列表：`{"key": "ctrl+shift+p", "action": "command.open"}`；加
`"mode": "tab"` 表示模态绑定（默认 `normal`）。DTM 独占控制台时会额外加载
`tty_keybindings`（Super 键、dwm 风格）。

动作：`tab.new`、`tab.close`、`tab.next`、`tab.prev`、`tab.select:N`、
`tab.send:N`、`pane.split_horizontal`、`pane.split_vertical`、`pane.close`、
`pane.zoom`、`pane.next`、`pane.prev`、`pane.focus_left|right|up|down`、
`pane.resize_left|right|up|down`、`command.open`、`theme.toggle`、
`tabbar.toggle`、`statusbar.toggle`、`viewnames.toggle`、`bars.toggle`、
`clipboard.copy`、`clipboard.paste`、`scroll.up|down|page_up|page_down|top|bottom`、
`view.back|forward|reload`、`mode.pane|tab|resize|scroll`、`mode.exit`、`quit`。

## 命令（命令面板）

用 `Ctrl+Shift+P`（或 `alt+x`，控制台上为 Super+p）打开。输入命令回车执行；
`help` 打印命令树。

| 命令 | 说明 |
|---|---|
| `tab new|close|next|prev|select N|send N` | 标签页管理 |
| `pane split-horizontal [spec]`、`pane split-vertical [spec]` | 分屏，可带视图 spec |
| `pane split-image FILE`、`pane close`、`pane zoom`、`pane next|prev`、`pane focus DIR`、`pane resize DIR` | 面板管理 |
| `theme dark|light|toggle` | 主题 |
| `view tabs|status|names`、`view rename NAME`、`view auto`、`view align ALIGN` | 界面与视图名称 |
| `view change MODULE[:ARG]` | 替换当前视图（`terminal`、`dummy`、`picture`、`browser`、`cef[:url]`） |
| `view navigate URL`、`view back|forward|reload` | 浏览器控制 |
| `mode pane|tab|resize|scroll` | 进入按键模式 |
| `image FILE`、`picture FILE` | 打开图片标签页 |
| `browser [URL]`、`cef [URL]` | 打开浏览器标签页 |
| `zoom`、`copy`、`paste`、`bars`、`quit`、`help` | 其他 |

## 快捷键

### 桌面预设（`keybindings`）

| 按键 | 模式 | 动作 |
|-----|------|--------|
| `alt+x` | normal | `command.open` |
| `ctrl+shift+p` | normal | `command.open` |
| `f6` | normal | `theme.toggle` |
| `ctrl+shift+b` | normal | `tabbar.toggle` |
| `ctrl+shift+j` | normal | `statusbar.toggle` |
| `ctrl+shift+n` | normal | `viewnames.toggle` |
| `ctrl+shift+t` | normal | `tab.new` |
| `ctrl+shift+q` | normal | `quit` |
| `ctrl+shift+c` | normal | `clipboard.copy` |
| `ctrl+shift+v` | normal | `clipboard.paste` |
| `ctrl+shift+z` | normal | `pane.zoom` |
| `ctrl+shift+right` | normal | `tab.next` |
| `ctrl+shift+left` | normal | `tab.prev` |
| `ctrl+alt+1` | normal | `tab.send:1` |
| `ctrl+alt+2` | normal | `tab.send:2` |
| `ctrl+alt+3` | normal | `tab.send:3` |
| `ctrl+alt+4` | normal | `tab.send:4` |
| `ctrl+alt+5` | normal | `tab.send:5` |
| `ctrl+alt+6` | normal | `tab.send:6` |
| `ctrl+alt+7` | normal | `tab.send:7` |
| `ctrl+alt+8` | normal | `tab.send:8` |
| `ctrl+alt+9` | normal | `tab.send:9` |
| `alt+shift+left` | normal | `view.back` |
| `alt+shift+right` | normal | `view.forward` |
| `alt+shift+r` | normal | `view.reload` |
| `alt+left` | normal | `pane.focus_left` |
| `alt+right` | normal | `pane.focus_right` |
| `alt+up` | normal | `pane.focus_up` |
| `alt+down` | normal | `pane.focus_down` |
| `ctrl+tab` | normal | `pane.next` |
| `ctrl+shift+tab` | normal | `pane.prev` |
| `alt+pageup` | normal | `pane.prev` |
| `alt+pagedown` | normal | `pane.next` |
| `alt+h` | normal | `pane.split_horizontal` |
| `alt+v` | normal | `pane.split_vertical` |
| `alt+w` | normal | `pane.close` |
| `ctrl+p` | normal | `mode.pane` |
| `ctrl+t` | normal | `mode.tab` |
| `ctrl+n` | normal | `mode.resize` |
| `shift+pageup` | normal | `scroll.page_up` |
| `shift+pagedown` | normal | `scroll.page_down` |
| `h` | pane | `pane.focus_left` |
| `alt+x` | pane | `command.open` |
| `f6` | pane | `theme.toggle` |
| `ctrl+shift+b` | pane | `tabbar.toggle` |
| `ctrl+shift+j` | pane | `statusbar.toggle` |
| `ctrl+shift+n` | pane | `viewnames.toggle` |
| `tab` | pane | `pane.next` |
| `shift+tab` | pane | `pane.prev` |
| `j` | pane | `pane.focus_down` |
| `k` | pane | `pane.focus_up` |
| `l` | pane | `pane.focus_right` |
| `n` | pane | `pane.split_horizontal` |
| `v` | pane | `pane.split_vertical` |
| `x` | pane | `pane.close` |
| `z` | pane | `pane.zoom` |
| `r` | pane | `mode.resize` |
| `t` | pane | `mode.tab` |
| `s` | pane | `mode.scroll` |
| `escape` | pane | `mode.exit` |
| `q` | pane | `mode.exit` |
| `n` | tab | `tab.new` |
| `alt+x` | tab | `command.open` |
| `f6` | tab | `theme.toggle` |
| `ctrl+shift+b` | tab | `tabbar.toggle` |
| `ctrl+shift+j` | tab | `statusbar.toggle` |
| `ctrl+shift+n` | tab | `viewnames.toggle` |
| `x` | tab | `tab.close` |
| `h` | tab | `tab.prev` |
| `l` | tab | `tab.next` |
| `1` | tab | `tab.select:1` |
| `2` | tab | `tab.select:2` |
| `3` | tab | `tab.select:3` |
| `4` | tab | `tab.select:4` |
| `5` | tab | `tab.select:5` |
| `6` | tab | `tab.select:6` |
| `7` | tab | `tab.select:7` |
| `8` | tab | `tab.select:8` |
| `9` | tab | `tab.select:9` |
| `shift+1` | tab | `tab.send:1` |
| `shift+2` | tab | `tab.send:2` |
| `shift+3` | tab | `tab.send:3` |
| `shift+4` | tab | `tab.send:4` |
| `shift+5` | tab | `tab.send:5` |
| `shift+6` | tab | `tab.send:6` |
| `shift+7` | tab | `tab.send:7` |
| `shift+8` | tab | `tab.send:8` |
| `shift+9` | tab | `tab.send:9` |
| `escape` | tab | `mode.exit` |
| `q` | tab | `mode.exit` |
| `h` | resize | `pane.resize_left` |
| `alt+x` | resize | `command.open` |
| `f6` | resize | `theme.toggle` |
| `ctrl+shift+b` | resize | `tabbar.toggle` |
| `ctrl+shift+j` | resize | `statusbar.toggle` |
| `ctrl+shift+n` | resize | `viewnames.toggle` |
| `l` | resize | `pane.resize_right` |
| `k` | resize | `pane.resize_up` |
| `j` | resize | `pane.resize_down` |
| `escape` | resize | `mode.exit` |
| `q` | resize | `mode.exit` |
| `k` | scroll | `scroll.up` |
| `alt+x` | scroll | `command.open` |
| `f6` | scroll | `theme.toggle` |
| `ctrl+shift+b` | scroll | `tabbar.toggle` |
| `ctrl+shift+j` | scroll | `statusbar.toggle` |
| `ctrl+shift+n` | scroll | `viewnames.toggle` |
| `j` | scroll | `scroll.down` |
| `u` | scroll | `scroll.page_up` |
| `d` | scroll | `scroll.page_down` |
| `g` | scroll | `scroll.top` |
| `shift+g` | scroll | `scroll.bottom` |
| `escape` | scroll | `mode.exit` |
| `q` | scroll | `mode.exit` |

### 控制台预设（`tty_keybindings`）

DTM 独占 VT 时在桌面预设之上追加：

| 按键 | 模式 | 动作 |
|-----|------|--------|
| `super+return` | normal | `pane.zoom` |
| `super+shift+return` | normal | `tab.new` |
| `super+p` | normal | `command.open` |
| `super+b` | normal | `bars.toggle` |
| `super+j` | normal | `pane.next` |
| `super+k` | normal | `pane.prev` |
| `super+tab` | normal | `tab.prev` |
| `super+shift+c` | normal | `pane.close` |
| `super+h` | normal | `pane.resize_left` |
| `super+l` | normal | `pane.resize_right` |
| `super+m` | normal | `pane.zoom` |
| `super+1` | normal | `tab.select:1` |
| `super+2` | normal | `tab.select:2` |
| `super+3` | normal | `tab.select:3` |
| `super+4` | normal | `tab.select:4` |
| `super+5` | normal | `tab.select:5` |
| `super+6` | normal | `tab.select:6` |
| `super+7` | normal | `tab.select:7` |
| `super+8` | normal | `tab.select:8` |
| `super+9` | normal | `tab.select:9` |
| `super+shift+1` | normal | `tab.send:1` |
| `super+shift+2` | normal | `tab.send:2` |
| `super+shift+3` | normal | `tab.send:3` |
| `super+shift+4` | normal | `tab.send:4` |
| `super+shift+5` | normal | `tab.send:5` |
| `super+shift+6` | normal | `tab.send:6` |
| `super+shift+7` | normal | `tab.send:7` |
| `super+shift+8` | normal | `tab.send:8` |
| `super+shift+9` | normal | `tab.send:9` |

可以用鼠标拖动面板边缘调整大小；拖动面板本体可移动它，拖到其他标签页上方
即可把面板移到该标签页。

## 视图

用命令面板（`view change`、`tab new@SPEC`）或 `tab.new@<spec>` 动作打开；
`SPEC` 为 `type` 或 `type:argument`。

| 类型 | 参数 | 说明 |
|---|---|---|
| `terminal` | 命令 | 默认；运行 `shell` |
| `cef` | URL | 带工具栏的内嵌 Chromium 面板 |
| `browser` | URL | 旧版 CDP 实现 |
| `picture`、`image` | file.png | 图片查看器 |
| `dummy` | | 占位视图 |
| `greeting` | | 启动动画提供者 |

## 录制

```bash
CTERM_RECORD=out.mp4 ./build/dtm                 # 默认 20 fps
CTERM_RECORD=out.mp4 CTERM_RECORD_FPS=30 ./build/dtm
CTERM_SCREENSHOT=out.bmp CTERM_SCREENSHOT_DELAY_MS=1500 ./build/dtm
```

录制基于 SDL 后端：从渲染器读回帧，补齐为恒定帧率并管道给 `ffmpeg`
（H.264、yuv420p）。正常退出后 mp4 自动完成收尾。

## 问候 GIF 与 `gif2aascii` 转换器

把任意动画 GIF 放到 `assets/greeting.gif`（或让 `greeting_gif` 指向你自己的
文件）。安装了 giflib 时还会构建 `build/gif2aascii`，可将 GIF 转换为旧版文本
`.aascii` 格式（调色板：`ascii`、`blocks`、`squares`、`dither`）：

```bash
./build/gif2aascii -w 190 -p blocks in.gif out.aascii
```

`.aascii` 播放器仍可用，但已废弃，推荐直接渲染 GIF。

## 环境变量

| 变量 | 说明 |
|---|---|
| `CTERM_CONFIG` | 配置路径覆盖 |
| `CTERM_TTY_KEYS` | 强制使用控制台快捷键预设 |
| `CTERM_CEF_ROOT`、`CTERM_CEF_LIBRARY`、`CTERM_CEF_RESOURCES` | CEF 路径 |
| `CTERM_CEF_SANDBOX` | `1` 启用 Chromium 沙箱 |
| `CTERM_RECORD`、`CTERM_RECORD_FPS` | 画面录制 |
| `CTERM_SCREENSHOT`、`CTERM_SCREENSHOT_DELAY_MS` | 截图后退出 |
| `CTERM_DRM_DUMP`、`CTERM_DRM_DUMP_DELAY_MS`、`CTERM_FBDEV_DUMP`、`CTERM_FBDEV_DUMP_DELAY_MS` | 导出控制台 framebuffer |
| `CTERM_BROWSER`、`CTERM_BROWSER_ARGS` | 旧版 CDP 浏览器可执行文件 |
| `CTERM_DEMO*`、`CTERM_SELFTEST_*` | 内部测试钩子 |

## 测试

```bash
cd build && ctest --output-on-failure
```

## 项目结构

```
src/            核心：终端模拟器、布局、配置、视图注册、CEF 胶水
backends/       sdl/（SDL3）、drm/（KMS/DRM）、fbdev/、共享软件渲染器
input/          libinput seat0 集成（poll 多路复用）
modules/        面板视图：terminal、picture、dummy、browser、cef、greeting
include/cterm/  公共头文件
tools/          gif2aascii
configs/        示例配置
themes/         示例 VSCode 主题
assets/         问候媒体
third_party/    自带的 CEF C API 头文件、args_dispatcher
docs/           文档
```

C API 命名空间保留历史上的 `ct_`/`CT_`/`CTERM_` 前缀。

## 许可证

MIT —— 见 [LICENSE](../LICENSE)。自带代码：CEF C API 头文件（BSD 风格，见
`third_party/cef`）、`args_dispatcher`（GPL-2.0-or-later，同一作者）。
