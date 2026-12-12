# Cinder 浏览器

`cinder-browser` 是 Thraka 方言的专用图形浏览器。窗口、帧缓冲、文字排版和 PPM 导出
由 C 实现；界面布局、面板、按钮、文字位置、颜色、状态机和键盘命令由
`界面.thr`（Thraka 程序）计算。

没有 HTML、CSS、JavaScript、Canvas、WebView 或声明式界面描述文件。

![浏览器窗口](../../文档/图片/浏览器截图.png)

## 运行

```bash
./Thraka/浏览器/可执行文件/cinder-browser
```

窗口内容为 1020×700，标题为 `Cinder Cell — Θράκα`。

命令行：

```text
cinder-browser                     打开原生窗口
cinder-browser --out F.ppm         无窗口渲染一帧
                                    [--width N --height N]
                                    [--example N]
                                    [--keys TEXT]
cinder-browser --selftest          浏览器与画布回归测试
cinder-browser --help
```

示例：

```bash
./Thraka/浏览器/可执行文件/cinder-browser --out frame.ppm
./Thraka/浏览器/可执行文件/cinder-browser --out help.ppm --keys 'βοήθεια\n'
./Thraka/浏览器/可执行文件/cinder-browser --out demo4.ppm --example 4
./Thraka/浏览器/可执行文件/cinder-browser --out small.ppm --width 640 --height 420
```

`--keys` 是一个小型按键脚本：

| 转义 | 按键 |
|---|---|
| `\n` | Enter |
| `\b` | Backspace |
| `\t` | Tab |
| `\e` | Escape |
| `\u{...}` / `\uXXXX` | Unicode 码点 |
| 其他字符 | 原样字符 |

导出尺寸小于 320×240 时按 320×240 处理。

## 界面命令

在窗口中输入：

| 命令 | 作用 |
|---|---|
| `τρέξε` | 运行编辑器里的源码 |
| `δείγμα N` 或数字 `N` | 载入第 N 个示例（1–6） |
| `καθάρισε` | 清空输出 |
| `βοήθεια` / `?` | 打开/关闭帮助浮层 |
| `επεξεργασία` | 进入多行编辑；Esc 保存，Enter 换行 |
| `έξοδος` | 退出 |

输入会做希腊语规范化（去重音、统一词尾 sigma），所以 `Τρέξε`、`τρεξε` 都能识别。

## 源码结构

```text
Thraka/浏览器/源代码/
├── gfx.c            RGBA 帧缓冲、CoreGraphics 光栅化、CoreText 文字、PPM
├── browser.c        Thraka 会话、场景回放、AppKit 窗口、键盘事件
├── main_browser.c   浏览器入口（--selftest 也在这里）
├── 界面.thr         Thraka 编写的界面布局、绘制和状态机
└── Makefile
```

核心解释器在 `../../解释器/源代码/`。浏览器构建会链接其中的
`util.c`、`value.c`、`reader.c`、`eval.c`、`builtins.c`、`embedded.c`、
`selftest.c`，加上本目录的三个 C 文件。

## 构建

```bash
make -C Thraka/浏览器/源代码
```

需要 macOS 的 AppKit、Foundation、CoreGraphics、CoreText。产物：
`Thraka/浏览器/可执行文件/cinder-browser`。

## 渲染流程

```text
界面.thr
  → 读取器/求值器（Thraka 方言）
  → 状态值
  → (σχεδιασε state)
  → SceneOp 列表（清屏/矩形/线/文字）
  → 场景回放
  → RGBA 帧缓冲
  → NSWindow 或 PPM
```

文字按 RTL/LTR 分段绘制，混合希腊语、希伯来语和拉丁字母时保持可读。

## 测试

```bash
./Thraka/浏览器/可执行文件/cinder-browser --selftest
```

覆盖语言核心、内嵌界面加载、状态初始化和画布 PPM 写出。像素级用例见
[`../../文档/交互测试.md`](../../文档/交互测试.md)。
