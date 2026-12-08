# BatchCharsetEncodingConvert

批量字符集编码检测与转换工具。基于 Qt 5 构建，集成 universalchardet 引擎实现编码自动识别，支持多线程并行处理。

## 功能特性

- **文件来源**：单个/多个文件、按文件类型递归扫描文件夹、直接把文件或文件夹拖进窗口
- **编码检测**：基于 universalchardet（Mozilla 通用字符集检测引擎）自动识别文件编码，支持 UTF-8、GBK、Big5、Shift_JIS、EUC-KR、ISO-8859 系列等主流编码
- **批量转换**：把文件从源编码转换为目标编码，可选保留 `.bak` 备份
- **转换预览**：转换前可对照查看"当前内容"与"转换后内容"，并提示有多少字符无法用目标编码表示
- **字符丢失告警**：目标编码无法表示某些字符时（会被写成 `?`），动手前先告警并给出具体例子；检查在后台线程完成，点「开始转换」不会卡界面
- **撤销转换**：转换后可用备份一键还原，只回退一步，还原后备份即被消耗。还原同样在后台线程执行，几十个大文件也不会卡界面
- **CSV 报告**：把列表中的文件名、路径、源/目标编码、状态、失败原因导出为 CSV（带 UTF-8 BOM，Excel 直接可读）
- **多线程架构**：文件扫描、编码检测、字符丢失预检、转换、预览、撤销六个阶段均在 `QThreadPool` 中并行执行，UI 不阻塞
- **灵活的编码设置**：
  - 逐行编辑：点击表格单元格直接修改单个文件的源编码或输出编码
  - 批量设置：工具栏「统一设置为...」一次性设置全部文件的输出编码
  - 多选设置：选中多行后右键可批量设置源编码或输出编码
  - 未知编码处理：转换时遇到无法识别的编码，弹窗让用户统一指定，而不是静默跳过
- **筛选与搜索**：按文件名/路径关键字 + 状态筛选，底部状态栏实时汇总各状态数量
- **进度与取消**：每个阶段均显示进度对话框（含已用时间与剩余时间估算），支持随时取消；取消后可直接重跑
- **双击打开**：双击文件名用系统默认程序打开
- **界面记忆**：窗口位置、列宽、备份选项、上次输出编码、上次目录与文件类型勾选自动保存

## 快捷键

| 快捷键 | 作用 |
|--------|------|
| `Ctrl+O` | 添加文件 |
| `Ctrl+Shift+O` | 添加文件夹 |
| `Ctrl+L` | 清空列表 |
| `Ctrl+Return` | 开始转换 |
| `Ctrl+P` | 预览选中文件的转换结果 |
| `Ctrl+Z` | 撤销选中文件的转换（从备份还原） |
| `Ctrl+E` | 导出 CSV 报告 |
| `Ctrl+F` | 定位到搜索框 |
| `Delete` | 移除选中行（表格有焦点时） |
| `Esc` | 清空筛选（搜索框有焦点时） |

## 支持的编码

UTF-8、UTF-8 BOM、UTF-16BE、UTF-16LE、UTF-32BE、UTF-32LE、ISO-2022-CN、BIG5、EUC-TW、GB18030、HZ-GB-2312、GBK、GB2312、ISO-8859-1 ~ ISO-8859-15、Shift_JIS、EUC-JP、EUC-KR、KOI8-R、KOI8-U、Windows-1250 ~ Windows-1258、TIS-620 等。

## 支持的文件类型

选择文件夹扫描时，可按以下类型筛选：

| 分类 | 扩展名 |
|------|--------|
| C/C++ | c, cpp, cc, cxx, h, hpp, hxx |
| HTML | html, htm |
| XML | xml |
| CSS | css |
| JavaScript | js, jsx |
| JSON | json |
| Python | py, pyw |
| Java | java |
| C# | cs |
| PHP | php |
| Ruby | rb |
| Go | go |
| Rust | rs |
| SQL | sql |
| Text | txt, log |
| Markdown | md, markdown |
| Config | ini, cfg, conf, properties |
| Shell | sh, bash, bat, cmd |
| YAML | yaml, yml |
| Lua | lua |
| Perl | pl, pm |
| Swift | swift |
| Kotlin | kt, kts |

## 项目结构

```
BatchCharsetEncodingConvert/
├── BatchCharsetConvert.pro      # Qt 项目文件
├── app.ico                      # 应用程序图标
├── app.rc                       # Windows 资源文件
├── translations.qrc             # 翻译资源
├── translations/
│   └── zh_CN.ts                 # 中文翻译（构建时由 lrelease 生成 .qm）
├── code/
│   ├── main.cpp                 # 程序入口，按系统语言加载翻译
│   ├── Widget.hpp/cpp           # 主窗口，UI 布局与业务调度
│   ├── FileScanWorker.hpp/cpp   # 文件扫描工作线程（QRunnable）
│   ├── EncodingDetectWorker.hpp/cpp  # 编码检测工作线程（QRunnable）
│   ├── FileConvertWorker.hpp/cpp     # 文件转换工作线程（QRunnable）
│   ├── CharsetDetector.hpp/cpp  # universalchardet 封装，继承 nsUniversalDetector
│   ├── EncodingNames.hpp/cpp    # 编码名解析、BOM 处理、字符丢失统计
│   ├── CharLossScanner.hpp/cpp  # 转换前的字符丢失抽查（后台线程）
│   ├── BackupUtil.hpp/cpp       # .bak / .bak.N 备份查找与还原
│   ├── PreviewDialog.hpp/cpp    # 转换预览对话框（内容异步加载）
│   ├── PreviewWorker.hpp/cpp    # 预览内容的后台计算
│   ├── ProgressDialog.hpp/cpp   # 任务进度对话框（不自带事件循环）
│   ├── RestoreWorker.hpp/cpp    # 从备份还原（撤销）的后台批量执行
│   ├── ReportWriter.hpp/cpp     # CSV 报告写出
│   └── ComboxDelegate.hpp/cpp   # 表格编码下拉框代理
└── universalchardet/            # universalchardet 字符集检测库源码
    ├── uchardet.h/cpp           # 库入口 API
    ├── nsUniversalDetector.h/cpp # 通用检测器基类
    ├── ns*Prober.h/cpp          # 各编码探测器
    └── LangModels/              # 30 个语言模型
```

## 架构设计

程序采用多阶段流水线，每个阶段通过 `QThreadPool` + `QRunnable` 实现多线程并行：

```
┌──────────────┐     ┌──────────────────┐     ┌──────────────────┐     ┌──────────────────┐
│  文件扫描     │     │   编码检测        │     │  字符丢失预检     │     │   文件转换        │
│ FileScan     │────>│ EncodingDetect   │────>│ CharLoss         │────>│ FileConvert      │
│ Worker       │     │ Worker (x N)     │     │ Scanner          │     │ Worker (x N)     │
└──────────────┘     └──────────────────┘     └──────────────────┘     └──────────────────┘
     单线程               多线程并行               单线程（抽查前 50 个）    多线程并行
     递归遍历             每文件一个任务            统计无法映射的字符       每文件一个任务
     按扩展名过滤         CharsetDetector                                 QSaveFile 原子写
                          (uchardet)                                      自动 .bak 备份
```

另有两个与主流程并行的后台任务：**预览**（`PreviewWorker`，按需触发）与**撤销**（`RestoreWorker`，批量从备份还原）。两者都在 `QThreadPool` 里跑，主线程只负责回填结果。

### 为什么不用 QProgressDialog

`QProgressDialog::setValue()` 在模态状态下会内部调用 `QCoreApplication::processEvents()`。这会带来一个隐蔽后果：**后台任务完成的信号会在「启动任务」那次调用还没返回时就被派发处理**，于是下一阶段（弹告警框、启动整批转换）嵌套在本次调用里执行完才返回 —— 表现为点一下「开始转换」卡好几秒，流程还可能被重入。

因此 `ProgressDialog` 自己实现，`setValue()` 只改控件、绝不转事件循环；启动路径上也一律不调用 `processEvents()`。测试 `ui4` 里有一条硬性断言：`convertToSlot()` 必须在 300 ms 内返回。

### 线程通信与任务生命周期

- Worker 通过 Qt 信号（`progressUpdated`、`scanCompleted`、`resultReady`、`taskFinished` 等）向主线程回报进度
- 每个任务持有独立的取消标志 `QSharedPointer<QAtomicInt>`，开始新任务时先把旧标志置位再换新对象，避免"取消后立刻重跑"时旧 worker 被重新唤醒
- worker 的三条退出路径（成功、失败、取消）都会发出 `taskFinished()`，界面按"已结束任务数"收尾，不依赖已处理文件数——否则取消后计数永远到不了总数，UI 会卡在忙碌态
- 字符丢失预检使用**独立的**取消标志：取消预检不会让随后的转换被误判为已取消；撤销同理
- 关闭窗口时若仍有任务在跑，会先询问；确认后置位全部取消标志、丢弃排队任务并等待线程退出，避免关闭时卡住
- 忙碌期间按钮会被禁用，快捷键也在 `addShortcut()` 里统一拦截——否则 `Ctrl+Z`、`Ctrl+L` 这类直接调槽函数的入口会绕过 `setEnabled` 造成重入

### 数据安全设计

编码转换是破坏性操作，以下几条是有意为之：

- **原子写入**：用 `QSaveFile` 先写临时文件再 `commit()` 替换，中途失败（磁盘满、被中断）原文件不受影响
- **不改行尾**：只做编码转换，不使用 `QFile::Text`（Windows 下会自动把 CRLF 掰成 LF）
- **备份不覆盖**：重名时依次使用 `.bak`、`.bak.1`、`.bak.2`……不会覆盖已有备份
- **编码名必须可解析**：目标编码不被 Qt 支持时直接报错，不静默退回本地编码（那会把文件写成乱码）
- **字符丢失提前告警**：Qt 在目标编码无法表示某字符时输出 `?` 且不报错，因此在转换前用 `QTextCodec::ConverterState::invalidChars` 统计并提示，避免"转完才发现丢字"
- **撤销只回退一步**：还原成功后该份备份即被删除，不会反复"恢复"到同一状态
- **备份查找不做逐下标探测**：找"最新备份"原先从 `.bak.9999` 倒序 `QFileInfo::exists`，最坏 10000 次系统调用（实测 84 ms/文件，撤销 50 个文件就要 4 秒）；改为一次目录列举后按名字匹配，2000 文件的目录里约 2.5 ms，且不会因中间被手动删掉某份而漏检
- **大列表不卡顿**：路径→行号建索引，转换进度回查与去重都是 O(1)，不再是每个文件扫全表

### 编码检测

`CharsetDetector` 继承 `nsUniversalDetector`，封装 universalchardet 的检测能力：
- `detectFile(QFile&)` — 读取文件内容并返回编码名称字符串
- `detectData(const QByteArray&)` — 对内存数据执行检测

检测结果仍为 unknown 时，会回退到纯 ASCII / 合法 UTF-8 判定；扩展区字符（代理对）按码点计数，不会被算成两个字符。

## 构建

### 环境要求

- Qt 5.15+
- C++ 编译器（MSVC / MinGW / GCC）
- qmake、lrelease（随 Qt 提供）

### 编译步骤

```bash
qmake BatchCharsetConvert.pro
make          # Linux / macOS
mingw32-make  # Windows MinGW
nmake         # Windows MSVC
```

`.ts` 会在构建时由 `lrelease` 自动编译成 `.qm` 并打进资源，无需手动执行。

或在 Qt Creator 中直接打开 `BatchCharsetConvert.pro` 构建。

### 国际化

界面源字符串为英文，中文翻译放在 `translations/zh_CN.ts`。翻译按系统语言自动加载：仅当系统语言为中文时加载 `zh_CN.qm` 与 Qt 自带的 `qtbase` 翻译。

修改界面文字后需重新提取并编译翻译：

```bash
lupdate BatchCharsetConvert.pro
lrelease translations/zh_CN.ts -qm translations/zh_CN.qm
```

## 使用说明

1. **添加文件**：点「添加文件...」选文件，点「添加文件夹...」按类型递归扫描目录，或直接把文件/文件夹拖进窗口
2. **查看编码**：列表会显示文件名、大小、检测到的源编码、输出编码和状态
3. **调整编码**：
   - 双击「编码」列修改源编码（自动检测不准确时）
   - 双击「输出编码」列修改目标编码
   - 工具栏「统一设置为...」一次性设置全部文件的输出编码
   - 选中多行后右键可批量设置
4. **先预览**：选中文件按 `Ctrl+P`，对照「当前内容」和「转换后」，确认不会丢字
5. **执行转换**：点「开始转换」（`Ctrl+Enter`）。若存在字符丢失风险会先告警；「备份」勾选框决定是否保留 `.bak`
6. **万一转错**：选中文件点「撤销转换」（`Ctrl+Z`）从备份还原，还原在后台进行、可随时取消
7. **留档**：点「导出报告...」（`Ctrl+E`）把本次结果存成 CSV

## 许可证

本项目使用的 universalchardet 库遵循 MPL 1.1 / GPL 2.0 / LGPL 2.1 三重许可证。