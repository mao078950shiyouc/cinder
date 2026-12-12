# Cinder 解释器

`cinder-c` 是 Cinder Language 的纯 C11 解释器。它实现两门共享语义的方言：

- **Cinder**：希伯来语关键字，规范词表；
- **Thraka（Θράκα）**：希腊语关键字，读取时归一化为规范词。

解释器不包含图形窗口；图形前端在 [`../Thraka/浏览器/`](../Thraka/浏览器/)，
是一个独立可执行文件 `cinder-browser`，两者共享同一套核心源码。

## 可执行文件

```bash
./解释器/可执行文件/cinder-c
```

无参数启动 REPL。macOS Finder 中双击它，会由 Terminal 打开并进入 REPL。

## 命令

```text
cinder-c                     交互 REPL
cinder-c repl                同上
cinder-c run FILE            执行 .cdn（Cinder）或 .thr（Thraka）；'-' 读 stdin
cinder-c eval [--lang cinder|thraka] 'SRC'
cinder-c demo [N]            运行内嵌示例 1–6
cinder-c serve               127.0.0.1:8103 纯文本 HTTP API
cinder-c --selftest          62 项回归测试
cinder-c --help
cinder-c --version
```

示例（在包根目录）：

```bash
./解释器/可执行文件/cinder-c run Cinder/示例/01_hello.cdn
./解释器/可执行文件/cinder-c run Thraka/示例/hello.thr
./解释器/可执行文件/cinder-c eval --lang thraka '(τυπωσε (* 6 7)) (νεα_γραμμη)'
```

## 源码结构

```text
解释器/源代码/
├── cinder.h      公共类型：值、cons、闭包、环境、AST、错误、解释器 API
├── util.c        缓冲、UTF-8、符号驻留、文件读写、诊断
├── value.c       值、列表、环境、打印、相等
├── reader.c      词法、注释、字符串、点对、引号、方言归一化、AST
├── eval.c        特殊形式、词法闭包、尾调用 trampoline、准引用
├── builtins.c    70 个内置过程、文件 IO、画布命令记录
├── embedded.c    内嵌的示例程序、HTTP 后端和浏览器界面程序
├── repl.c        交互 REPL
├── http.c        手写 HTTP/1.1 服务
├── selftest.c    纯 C 回归测试（解释器构建 62 项）
├── main.c        CLI
└── Makefile
```

浏览器构建会复用 `cinder.h`、`util.c`、`value.c`、`reader.c`、`eval.c`、
`builtins.c`、`embedded.c` 和 `selftest.c`，并加上 `Thraka/浏览器/源代码` 下的
`gfx.c`、`browser.c`、`main_browser.c`。

## 构建

```bash
make -C 解释器/源代码
```

产物：`解释器/可执行文件/cinder-c`。解释器只链接 C 标准库和 `-lm`，不依赖图形框架。

直接编译：

```bash
cc -std=c11 -O2 -Wall -Wextra -Wpedantic \
   -o 解释器/可执行文件/cinder-c 解释器/源代码/*.c -lm
```

## 设计要点

- **读取阶段方言归一化**：希腊语别名映射到希伯来语规范词，求值器只看到一套名字。
- **词法闭包**：函数捕获定义处环境；`קבע` 修改已有绑定。
- **尾调用 trampoline**：尾位置调用不增长 C 栈；非尾递归仍受 C 栈限制。
- **检查溢出**：整数溢出、除零、模零都报语言错误，不静默环绕。
- **内嵌资源**：示例、HTTP 后端和浏览器界面在编译期嵌入 C 字符串，运行时不需要
  外部界面文件。
- **无宿主依赖**：没有其他语言的实现或运行期脚本；源码全部是 C11。

## 测试

```bash
./解释器/可执行文件/cinder-c --selftest
```

覆盖读取器、方言、算术、列表、字符串、闭包、尾调用、文件 IO、错误、内嵌示例
和 HTTP 后端程序加载。详细交互测试见
[`../文档/交互测试.md`](../文档/交互测试.md)。
