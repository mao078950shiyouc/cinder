# Cinder Language

Cinder 是一门通用 S 表达式编程语言，包含两门共享语义的方言：

- **Cinder**：使用希伯来语关键字，适合后端程序、脚本、HTTP 服务和命令行工具。
- **Thraka（Θράκα）**：使用希腊语关键字，适合前端程序、界面布局、绘制和键盘事件。

两门方言共用一个 **纯 C11 解释器**。解释器、命令行、HTTP 服务、画布、文字排版、
原生窗口和 PPM 导出全部由 C 源码实现；没有其他编程语言的实现版本，
没有运行期脚本，也没有 WebView、HTML、CSS 或 JavaScript。

![Cinder 浏览器](文档/图片/浏览器截图.png)

## 目录

```text
Cinder-Language/
├── README.md
├── LICENSE
├── 文档/
│   ├── 语言语法.md          # 从零开始教程 + 完整语法规则
│   ├── 架构说明.md          # 解释器、浏览器和文件结构
│   ├── 交互测试.md          # 多种交互方式的测试记录
│   └── 图片/
│       └── 浏览器截图.png
├── 解释器/
│   ├── README.md
│   ├── 源代码/              # 纯 C11：reader、求值器、内置过程、REPL、HTTP
│   └── 可执行文件/
│       └── cinder-c
├── Cinder/
│   ├── README.md            # 后端语言入门
│   ├── 文档/
│   │   └── 语法速查.md
│   └── 示例/
│       ├── 01_hello.cdn
│       ├── 02_counter.cdn
│       ├── 03_lists.cdn
│       ├── 04_recursion.cdn
│       ├── 05_variadic.cdn
│       ├── 06_io.cdn
│       ├── 07_http_server.cdn
│       └── 数据/io-data.txt
└── Thraka/
    ├── README.md            # 前端语言入门
    ├── 文档/
    │   └── 语法速查.md
    ├── 示例/
    │   ├── hello.thr
    │   └── lists.thr
    └── 浏览器/
        ├── README.md
        ├── 源代码/
        │   ├── gfx.c
        │   ├── browser.c
        │   ├── main_browser.c
        │   ├── 界面.thr
        │   └── Makefile
        └── 可执行文件/
            └── cinder-browser
```

## 快速开始

以下命令都在包根目录执行。

### 交互式解释器

```bash
./解释器/可执行文件/cinder-c
```

```text
cinder> (הדפס "שלום, עולם!") (שורה_חדשה)
שלום, עולם!
cinder> :lang thraka
language: Θράκα (Ελληνικά)
θράκα> (τυπωσε (* 6 7)) (νεα_γραμμη)
42
θράκα> :quit
```

直接双击 `解释器/可执行文件/cinder-c` 时，macOS 会以 Terminal 打开它并进入 REPL。

### 运行程序

```bash
./解释器/可执行文件/cinder-c run Cinder/示例/01_hello.cdn
./解释器/可执行文件/cinder-c run Thraka/示例/hello.thr
./解释器/可执行文件/cinder-c demo 4
./解释器/可执行文件/cinder-c eval --lang thraka '(τυπωσε (* 6 7)) (νεα_γραμμη)'
```

`.cdn` 自动使用 Cinder 方言，`.thr` 自动使用 Thraka 方言。

### 浏览器

```bash
./Thraka/浏览器/可执行文件/cinder-browser
./Thraka/浏览器/可执行文件/cinder-browser --out frame.ppm
./Thraka/浏览器/可执行文件/cinder-browser --out help.ppm --keys 'βοήθεια\n'
```

浏览器窗口的内容由 `Thraka/浏览器/源代码/界面.thr` 计算：
面板、按钮、文字、状态栏和帮助浮层都是 Thraka 程序发出的绘制命令，
C 只负责把这些命令光栅化成像素。

### HTTP 服务

```bash
./解释器/可执行文件/cinder-c serve
curl -s http://127.0.0.1:8103/api/health
curl -s --data-binary '(הדפס (+ 40 2)) (שורה_חדשה)' http://127.0.0.1:8103/api/run
```

## 学习路径

1. 读 [`文档/语言语法.md`](文档/语言语法.md) 第 0 节“从零开始”，在 REPL 里逐段输入。
2. 读 [`Cinder/README.md`](Cinder/README.md) 了解后端语言和文件执行。
3. 读 [`Thraka/README.md`](Thraka/README.md) 了解前端语言和浏览器。
4. 对照 [`文档/语言语法.md`](文档/语言语法.md) 第 3、4 节查特殊形式和内置过程。
5. 修改 `Cinder/示例` 和 `Thraka/示例` 中的程序，运行、观察、再修改。

`Cinder/文档/语法速查.md` 和 `Thraka/文档/语法速查.md` 是单页速查表，适合写代码时放在旁边。

## 解释器版本

解释器只提供 **C11 版**，没有其他语言的实现版本。Cinder 与 Thraka 共用同一份源码：

- 语言核心：`解释器/源代码/` 中的 `reader.c`、`eval.c`、`builtins.c` 等；
- 命令行/REPL/HTTP：`repl.c`、`http.c`、`main.c`；
- 图形前端：`Thraka/浏览器/源代码/` 中的 `gfx.c`、`browser.c` 和 `界面.thr`。

源码按模块拆分，便于阅读和修改；没有为不同方言复制解释器。

## 构建

解释器不需要系统框架：

```bash
make -C 解释器/源代码
```

浏览器需要 macOS 的 AppKit、Foundation、CoreGraphics、CoreText：

```bash
make -C Thraka/浏览器/源代码
```

构建产物：

- `解释器/可执行文件/cinder-c`
- `Thraka/浏览器/可执行文件/cinder-browser`

也可以直接调用 `cc`，见 [`文档/语言语法.md`](文档/语言语法.md) 第 7 节。

## 测试

```bash
./解释器/可执行文件/cinder-c --selftest
./Thraka/浏览器/可执行文件/cinder-browser --selftest
```

- 解释器自检：62 项。
- 浏览器自检：64 项（包含画布和界面程序）。
- 交互方式、HTTP、PPM 渲染和窗口测试记录见 [`文档/交互测试.md`](文档/交互测试.md)。

## 设计原则

- **纯 C11**：解释器和浏览器源码中没有其他编程语言的实现文件。
- **无宿主依赖**：不需要其他语言运行时或任何脚本；程序启动后只依赖系统 C 库
  和 macOS 图形框架的 C 接口。
- **自绘界面**：没有 HTML/CSS/JS、WebView 或声明式界面描述；像素由 C 帧缓冲和
  CoreGraphics/CoreText 写出，布局和内容由 Thraka 程序计算。
- **两门方言，一套语义**：Cinder 与 Thraka 共享读取器、求值器、闭包、尾调用、
  内置过程和错误模型。

## 许可证

MIT，见 [`LICENSE`](LICENSE)。
