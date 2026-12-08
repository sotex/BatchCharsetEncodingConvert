#include "Widget.hpp"
#include "CharsetDetector.hpp"
#include "ComboxDelegate.hpp"
#include "FileScanWorker.hpp"
#include "EncodingDetectWorker.hpp"
#include "FileConvertWorker.hpp"

#include <QHeaderView>
#include <QStandardItemModel>
#include <QStringList>
#include <QTableView>
#include <QAbstractItemView>
#include <QMenu>
#include <QComboBox>
#include <QLabel>
#include <QAction>
#include <set>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QTextStream>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QMessageBox>
#include <QApplication>
#include <QClipboard>
#include <QVector>
#include <QPair>
#include <QSet>
#include <QDesktopServices>
#include <QUrl>
#include <QProcess>
#include <QModelIndexList>
#include <algorithm>


Widget::Widget(QWidget* parent)
    : QWidget(parent)
    , ui_fileTable(nullptr)
    , ui_fileModel(nullptr)
    , ui_fileSelect(nullptr)
    , ui_dirSelect(nullptr)
    , ui_clearList(nullptr)
    , ui_ConvertTo(nullptr)
    , ui_Exit(nullptr)
    , ui_uniformOut(nullptr)
    , ui_statusBar(nullptr)
    , m_contextMenu(nullptr)
    , m_applyToAllUnknown(false)
    , m_busy(false)
    , m_threadPool(nullptr)
    , m_cancelFlag(0)
    , m_progressDialog(nullptr)
    , m_totalFilesToProcess(0)
    , m_processedFiles(0)
    , m_conversionSuccessCount(0)
    , m_conversionFailCount(0)
{
    this->setWindowTitle(tr("Batch Charset Encoding Conversion" /* "批量字符集编码转换" */));
    this->setMinimumSize(760, 460);

    // 注册FileEncodingResult到元类型系统
    qRegisterMetaType<FileEncodingResult>("FileEncodingResult");

    // 初始化线程池
    m_threadPool = new QThreadPool(this);
    m_threadPool->setMaxThreadCount(qMin(4, QThread::idealThreadCount()));

    // 初始化文件表
    initFileTable();

    // 底部状态栏
    ui_statusBar = new QLabel(this);
    ui_statusBar->setTextInteractionFlags(Qt::TextSelectableByMouse);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    layout->addWidget(ui_fileTable, 1);
    layout->addWidget(ui_statusBar);
    setLayout(layout);

    // 初始化工具栏与按钮（插入到表格上方）
    initToolBar();

    updateStatusBar();
    updateActionStates();
}

Widget::~Widget() {}

void Widget::initToolBar()
{
    // 初始化按钮
    ui_fileSelect = new QPushButton(tr("Add Files..." /* "添加文件..." */), this);
    ui_fileSelect->setToolTip(tr("Add one or more text files to the list" /* "向列表中添加一个或多个文本文件" */));
    connect(ui_fileSelect, &QPushButton::clicked, this, &Widget::fileSelectSlot);

    ui_dirSelect = new QPushButton(tr("Add Folder..." /* "添加文件夹..." */), this);
    ui_dirSelect->setToolTip(tr("Scan a folder recursively and add matching files" /* "递归扫描文件夹并添加匹配的文件" */));
    connect(ui_dirSelect, &QPushButton::clicked, this, &Widget::dirSelectSlot);

    ui_clearList = new QPushButton(tr("Clear List" /* "清空列表" */), this);
    ui_clearList->setToolTip(tr("Remove all files from the list" /* "移除列表中的全部文件" */));
    connect(ui_clearList, &QPushButton::clicked, this, &Widget::onClearList);

    // 统一输出编码：主界面直接可设，不必再去表头右键菜单
    QLabel* uniformLabel = new QLabel(tr("Output:" /* "统一输出：" */), this);
    ui_uniformOut = ComboxDelegate::createEncodeComboBox(this, true);
    ui_uniformOut->setMinimumWidth(130);
    ui_uniformOut->setToolTip(tr("Set the output encoding for every file in the list" /* "为列表中所有文件设置统一的输出编码" */));
    ui_uniformOut->setEditable(false);
    // 首项为占位提示，避免误以为已批量应用
    ui_uniformOut->insertItem(0, tr("Set for all..." /* "统一设置为..." */));
    ui_uniformOut->setCurrentIndex(0);
    connect(ui_uniformOut, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &Widget::onUniformOutputChanged);

    ui_ConvertTo = new QPushButton(tr("Convert Now" /* "开始转换" */), this);
    ui_ConvertTo->setToolTip(tr("Convert all files that need conversion" /* "转换所有需要转换的文件" */));
    ui_ConvertTo->setDefault(true);
    connect(ui_ConvertTo, &QPushButton::clicked, this, &Widget::convertToSlot);

    ui_Exit = new QPushButton(tr("Exit" /* "退出" */), this);
    connect(ui_Exit, &QPushButton::clicked, this, &Widget::close);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    btnLayout->setSpacing(8);
    btnLayout->addWidget(ui_fileSelect);
    btnLayout->addWidget(ui_dirSelect);
    btnLayout->addWidget(ui_clearList);
    btnLayout->addStretch();
    btnLayout->addWidget(uniformLabel);
    btnLayout->addWidget(ui_uniformOut);
    btnLayout->addWidget(ui_ConvertTo);
    btnLayout->addWidget(ui_Exit);

    QVBoxLayout* mainLayout = qobject_cast<QVBoxLayout*>(this->layout());
    if (mainLayout) {
        mainLayout->insertLayout(0, btnLayout);
    }
}

void Widget::fileSelectSlot()
{
    QStringList filenames = QFileDialog::getOpenFileNames(
        this, tr("Select Files" /* "选择文件" */));
    if (filenames.isEmpty()) {
        return;
    }

    QStringList newFiles;
    int duplicates = 0;
    for (const QString& f : filenames) {
        if (isDuplicatePath(f)) {
            duplicates++;
            continue;
        }
        newFiles.append(f);
    }

    if (!newFiles.isEmpty()) {
        addToFileModel(newFiles);
    }

    if (duplicates > 0) {
        QMessageBox::information(this, tr("Info" /* "提示" */),
            tr("%1 file(s) are already in the list and were skipped." /* "有 %1 个文件已在列表中，已跳过。" */)
                .arg(duplicates));
    }
    updateStatusBar();
    updateActionStates();
}

void Widget::dirSelectSlot()
{
    // 选择文件夹
    QString dirPath = QFileDialog::getExistingDirectory(this, tr("Select Folder" /* "选择文件夹" */));
    if (dirPath.isEmpty()) {
        return;
    }

    // 定义常用文本文件类型（格式：显示名称, 扩展名列表）
    QVector<QPair<QString, QStringList>> fileTypes = {
        {tr("C/C++ Source Code" /* "C/C++ 源代码" */), {"c", "cpp", "cc", "cxx", "h", "hpp", "hxx"}},
        {tr("HTML Source Code" /* "HTML 源代码" */), {"html", "htm"}},
        {tr("XML Files" /* "XML 文件" */), {"xml"}},
        {tr("CSS Files" /* "CSS 文件" */), {"css"}},
        {tr("JavaScript Files" /* "JavaScript 文件" */), {"js", "jsx"}},
        {tr("JSON Files" /* "JSON 文件" */), {"json"}},
        {tr("Python Files" /* "Python 文件" */), {"py", "pyw"}},
        {tr("Java Files" /* "Java 文件" */), {"java"}},
        {tr("C# Source Code" /* "C# 源代码" */), {"cs"}},
        {tr("PHP Files" /* "PHP 文件" */), {"php"}},
        {tr("Ruby Files" /* "Ruby 文件" */), {"rb"}},
        {tr("Go Files" /* "Go 文件" */), {"go"}},
        {tr("Rust Files" /* "Rust 文件" */), {"rs"}},
        {tr("SQL Files" /* "SQL 文件" */), {"sql"}},
        {tr("Text Files" /* "文本文件" */), {"txt", "log"}},
        {tr("Markdown Files" /* "Markdown 文件" */), {"md", "markdown"}},
        {tr("Configuration Files" /* "配置文件" */), {"ini", "cfg", "conf", "properties"}},
        {tr("Shell Scripts" /* "Shell 脚本" */), {"sh", "bash", "bat", "cmd"}},
        {tr("YAML Files" /* "YAML 文件" */), {"yaml", "yml"}},
        {tr("Lua Files" /* "Lua 文件" */), {"lua"}},
        {tr("Perl Files" /* "Perl 文件" */), {"pl", "pm"}},
        {tr("Swift Files" /* "Swift 文件" */), {"swift"}},
        {tr("Kotlin Files" /* "Kotlin 文件" */), {"kt", "kts"}},
        {tr("All Source Files" /* "所有源代码文件" */), {"c", "cpp", "cc", "cxx", "h", "hpp", "hxx", "java", "py", "js", "go", "rs", "cs", "php", "rb", "swift", "kt"}}
    };

    // 创建文件类型选择对话框
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Select File Types" /* "选择文件类型" */));
    dialog.setMinimumSize(400, 500);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    // 创建列表框用于多选
    QListWidget* listWidget = new QListWidget(&dialog);
    listWidget->setSelectionMode(QAbstractItemView::MultiSelection);

    for (const auto& type : fileTypes) {
        QListWidgetItem* item = new QListWidgetItem(type.first, listWidget);
        item->setData(Qt::UserRole, type.second);  // 存储扩展名列表
        item->setCheckState(Qt::Checked);  // 默认全选
    }

    // 全选/取消全选按钮
    QHBoxLayout* btnLayout = new QHBoxLayout;
    QPushButton* selectAllBtn = new QPushButton(tr("Select All" /* "全选" */), &dialog);
    QPushButton* deselectAllBtn = new QPushButton(tr("Deselect All" /* "全不选" */), &dialog);
    QPushButton* okBtn = new QPushButton(tr("OK" /* "确定" */), &dialog);
    QPushButton* cancelBtn = new QPushButton(tr("Cancel" /* "取消" */), &dialog);

    btnLayout->addWidget(selectAllBtn);
    btnLayout->addWidget(deselectAllBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);

    mainLayout->addWidget(listWidget);
    mainLayout->addLayout(btnLayout);

    // 连接按钮信号
    connect(selectAllBtn, &QPushButton::clicked, [&]() {
        for (int i = 0; i < listWidget->count(); ++i) {
            listWidget->item(i)->setCheckState(Qt::Checked);
        }
    });

    connect(deselectAllBtn, &QPushButton::clicked, [&]() {
        for (int i = 0; i < listWidget->count(); ++i) {
            listWidget->item(i)->setCheckState(Qt::Unchecked);
        }
    });

    connect(okBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    // 收集选中的扩展名
    QStringList selectedExtensions;
    for (int i = 0; i < listWidget->count(); ++i) {
        QListWidgetItem* item = listWidget->item(i);
        if (item->checkState() == Qt::Checked) {
            QStringList extensions = item->data(Qt::UserRole).toStringList();
            selectedExtensions.append(extensions);
        }
    }

    if (selectedExtensions.isEmpty()) {
        QMessageBox::warning(this, tr("Warning" /* "警告" */),
                             tr("Please select at least one file type." /* "请至少选择一种文件类型。" */));
        return;
    }

    // 启动后台文件扫描任务
    startFileScanning(dirPath, selectedExtensions);
}

void Widget::convertToSlot()
{
    // 启动后台文件转换任务
    startFileConversion();
}

bool Widget::isDuplicatePath(const QString& filePath) const
{
    const QString key = QDir::cleanPath(QFileInfo(filePath).absoluteFilePath());
    for (int row = 0; row < ui_fileModel->rowCount(); ++row) {
        QStandardItem* item = ui_fileModel->item(row, COL_FULLPATH);
        if (item && QDir::cleanPath(QFileInfo(item->text()).absoluteFilePath()) == key) {
            return true;
        }
    }
    return false;
}

QString Widget::formatSize(qint64 bytes) const
{
    if (bytes < 1024) {
        return QString::number(bytes) + " B";
    }
    if (bytes < 1024 * 1024) {
        return QString::number(bytes / 1024) + " K";
    }
    if (bytes < 1024LL * 1024 * 1024) {
        return QString::number(bytes / 1024 / 1024) + " M";
    }
    return QString::number(bytes / 1024 / 1024 / 1024) + " G";
}

int Widget::rowStatus(int row) const
{
    QStandardItem* item = ui_fileModel->item(row, COL_STATUS);
    if (!item) {
        return StatusPending;
    }
    return item->data(Qt::UserRole).toInt();
}

void Widget::setRowStatus(int row, int status)
{
    QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
    if (!statusItem) {
        return;
    }

    statusItem->setData(status, Qt::UserRole);

    QString text;
    QColor  foreground;
    switch (status) {
    case StatusSkipped:
        text = tr("No change" /* "无需转换" */);
        foreground = QColor(0x80, 0x80, 0x80);
        break;
    case StatusDone:
        text = tr("Converted" /* "已转换" */);
        foreground = QColor(0x1b, 0x7f, 0x3b);
        break;
    case StatusFailed:
        text = tr("Failed" /* "失败" */);
        foreground = QColor(0xc0, 0x2b, 0x2b);
        break;
    case StatusUnknown:
        text = tr("Needs encoding" /* "待指定编码" */);
        foreground = QColor(0xb3, 0x6b, 0x00);
        break;
    case StatusPending:
    default:
        text = tr("Ready" /* "待转换" */);
        foreground = QColor(0x1a, 0x5f, 0xb5);
        break;
    }

    statusItem->setText(text);
    statusItem->setForeground(foreground);
    statusItem->setTextAlignment(Qt::AlignCenter);
}

void Widget::applyUniformOutput(const QString& encoding)
{
    if (encoding.isEmpty()) {
        return;
    }
    for (int row = 0; row < ui_fileModel->rowCount(); ++row) {
        QStandardItem* outItem = ui_fileModel->item(row, COL_OUT_ENCODE);
        if (outItem) {
            outItem->setText(encoding);
        }
        if (rowStatus(row) == StatusUnknown) {
            continue;
        }
        QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
        if (fromItem && fromItem->text() == encoding) {
            setRowStatus(row, StatusSkipped);
        }
        else {
            setRowStatus(row, StatusPending);
        }
    }
    updateStatusBar();
    updateActionStates();
}

QString Widget::uniformOutputEncoding() const
{
    if (!ui_uniformOut || ui_uniformOut->currentIndex() <= 0) {
        return QString();
    }
    return ui_uniformOut->currentText();
}

void Widget::onUniformOutputChanged(int index)
{
    if (index <= 0) {
        return;
    }
    applyUniformOutput(ui_uniformOut->currentText());
}

void Widget::onClearList()
{
    if (ui_fileModel->rowCount() == 0) {
        return;
    }
    const auto reply = QMessageBox::question(
        this, tr("Clear List" /* "清空列表" */),
        tr("Remove all %1 file(s) from the list?\nThis does not modify any file on disk." /* "从列表中移除全部 %1 个文件？\n此操作不会修改磁盘上的文件。" */)
            .arg(ui_fileModel->rowCount()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (reply != QMessageBox::Yes) {
        return;
    }
    ui_fileModel->removeRows(0, ui_fileModel->rowCount());
    m_failures.clear();
    updateStatusBar();
    updateActionStates();
}

void Widget::onSelectionChanged()
{
    updateStatusBar();
    updateActionStates();
}

void Widget::addToFileModel(QStringList filenames)
{
    CharsetDetector det;
    const QString defaultOut = uniformOutputEncoding();
    const QString outEncode = defaultOut.isEmpty() ? QStringLiteral("UTF-8") : defaultOut;

    ui_fileTable->setSortingEnabled(false);

    for (auto& filename : filenames) {
        QFile file(filename);
        if (!file.open(QFile::ReadOnly)) {
            qDebug() << "Open file failed " << filename;
            continue;
        }
        qint64  filesize = file.size();
        QString encode   = det.detectFile(file);
        file.close();

        const bool unknown = (encode.isEmpty() || encode == QLatin1String("unknow"));

        QList<QStandardItem*> items;
        items.append(new QStandardItem(QFileInfo(filename).fileName()));
        items.back()->setToolTip(filename);

        items.append(new QStandardItem(formatSize(filesize)));
        items[1]->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

        // 未知编码交由状态列表达，不再直接显示原始标记
        items.append(new QStandardItem(unknown ? tr("Unknown" /* "未知" */) : encode));

        // 输出编码默认 UTF-8，避免整表默认“无需转换”
        items.append(new QStandardItem(outEncode));

        QStandardItem* statusItem = new QStandardItem();
        statusItem->setTextAlignment(Qt::AlignCenter);
        items.append(statusItem);

        // 保存完整路径到隐藏列
        items.append(new QStandardItem(filename));

        ui_fileModel->appendRow(items);

        const int row = ui_fileModel->rowCount() - 1;
        if (unknown) {
            setRowStatus(row, StatusUnknown);
        }
        else if (encode == outEncode) {
            setRowStatus(row, StatusSkipped);
        }
        else {
            setRowStatus(row, StatusPending);
        }
    }
}

void Widget::initFileTable()
{
    ui_fileModel = new QStandardItemModel(this);
    QStringList tableheader = {
        tr("File Name" /* "文件名" */),
        tr("Size" /* "大小" */),
        tr("Encoding" /* "编码" */),
        tr("Output Encoding" /* "输出编码" */),
        tr("Status" /* "状态" */),
        tr("Path" /* "路径" */)
    };
    for (int i = 0; i < tableheader.size(); ++i) {
        QStandardItem* item = new QStandardItem(tableheader[i]);
        ui_fileModel->setHorizontalHeaderItem(i, item);
    }

    ui_fileTable = new QTableView(this);
    ui_fileTable->setModel(ui_fileModel);

    ui_fileTable->setEditTriggers(QAbstractItemView::DoubleClicked
                                  | QAbstractItemView::SelectedClicked
                                  | QAbstractItemView::EditKeyPressed);
    ui_fileTable->setSelectionBehavior(QAbstractItemView::SelectItems);
    ui_fileTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui_fileTable->setAlternatingRowColors(true);
    ui_fileTable->verticalHeader()->setVisible(false);
    ui_fileTable->setWordWrap(false);

    // 排序先关闭，批量插入时避免逐行重排
    ui_fileTable->setSortingEnabled(false);

    ui_fileTable->setItemDelegateForColumn(COL_ENCODE, new ComboxDelegate(this, false));
    ui_fileTable->setItemDelegateForColumn(COL_OUT_ENCODE, new ComboxDelegate(this, true));

    // 表头右键菜单
    QHeaderView* headerView = ui_fileTable->horizontalHeader();
    headerView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(headerView, &QHeaderView::customContextMenuRequested, this, &Widget::onHeaderContextMenu);

    // 数据行右键菜单
    ui_fileTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui_fileTable, &QTableView::customContextMenuRequested, this, &Widget::onTableContextMenu);

    // 选中变化 -> 更新统计
    connect(ui_fileTable->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &Widget::onSelectionChanged);

    // 隐藏完整路径列
    ui_fileTable->setColumnHidden(COL_FULLPATH, true);

    // 列宽策略：文件名列自适应拉伸，其余按内容/固定
    headerView->setSectionResizeMode(COL_NAME, QHeaderView::Stretch);
    headerView->setSectionResizeMode(COL_SIZE, QHeaderView::ResizeToContents);
    headerView->setSectionResizeMode(COL_ENCODE, QHeaderView::Interactive);
    headerView->setSectionResizeMode(COL_OUT_ENCODE, QHeaderView::Interactive);
    headerView->setSectionResizeMode(COL_STATUS, QHeaderView::ResizeToContents);
    headerView->setStretchLastSection(false);

    ui_fileTable->setColumnWidth(COL_ENCODE, 130);
    ui_fileTable->setColumnWidth(COL_OUT_ENCODE, 130);
}

void Widget::scanFilesRecursively(QDir dir, const QStringList& extensions, QStringList& fileList)
{
    // 设置过滤器，只列出文件和目录
    dir.setFilter(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);

    // 获取当前目录下的所有条目
    QFileInfoList entries = dir.entryInfoList();

    for (const QFileInfo& entry : entries) {
        if (entry.isDir()) {
            // 递归处理子目录
            QDir subDir(entry.absoluteFilePath());
            scanFilesRecursively(subDir, extensions, fileList);
        }
        else if (entry.isFile()) {
            // 检查文件扩展名是否匹配（不区分大小写）
            QString ext = entry.suffix().toLower();
            if (extensions.contains(ext)) {
                fileList.append(entry.absoluteFilePath());
            }
        }
    }
}

void Widget::onHeaderContextMenu(const QPoint& pos)
{
    QHeaderView* header = ui_fileTable->horizontalHeader();
    int column = header->logicalIndexAt(pos);
    if (column < 0) {
        return;
    }

    QMenu menu(this);
    if (column == COL_ENCODE) {
        QAction* action = menu.addAction(tr("Set File Encoding for All" /* "统一设置文件编码" */));
        connect(action, &QAction::triggered, this, &Widget::onSetSelectedEncode);
    }
    else if (column == COL_OUT_ENCODE) {
        QAction* action = menu.addAction(tr("Set Uniform Output Encoding" /* "统一设置输出编码" */));
        connect(action, &QAction::triggered, this, &Widget::onSetUniformOutEncode);
    }
    else {
        return;
    }

    menu.exec(header->mapToGlobal(pos));
}

void Widget::onTableContextMenu(const QPoint& pos)
{
    QModelIndex index = ui_fileTable->indexAt(pos);
    if (!index.isValid()) {
        return;
    }

    QModelIndexList selectedIndexes = ui_fileTable->selectionModel()->selectedIndexes();
    QSet<int> selectedRows;
    QSet<int> selectedColumns;
    for (const auto& idx : selectedIndexes) {
        selectedRows.insert(idx.row());
        selectedColumns.insert(idx.column());
    }
    int selectedCount = selectedRows.size();

    QMenu menu(this);

    // 多行且只选中同一列时，提供该列的批量设置
    if (selectedCount > 1 && selectedColumns.size() == 1) {
        int selectedColumn = *selectedColumns.constBegin();
        if (selectedColumn == COL_ENCODE) {
            QAction* act = menu.addAction(tr("Set File Encoding" /* "设置文件编码" */));
            connect(act, &QAction::triggered, this, &Widget::onSetSelectedEncode);
        }
        else if (selectedColumn == COL_OUT_ENCODE) {
            QAction* act = menu.addAction(tr("Set Output Encoding" /* "设置输出编码" */));
            connect(act, &QAction::triggered, this, &Widget::onSetSelectedOutEncode);
        }
    }

    // 所有列都提供文件操作，不再只限前两列
    if (selectedCount == 1) {
        QAction* openLocationAction = menu.addAction(tr("Open Location" /* "打开所在位置" */));
        QAction* openDefaultAction = menu.addAction(tr("Open with Default App" /* "用默认程序打开" */));
        QAction* copyPathAction = menu.addAction(tr("Copy Full Path" /* "复制完整路径" */));
        QAction* removeAction = menu.addAction(tr("Remove" /* "移除" */));

        connect(openLocationAction, &QAction::triggered, this, &Widget::onOpenFileLocation);
        connect(openDefaultAction, &QAction::triggered, this, &Widget::onOpenWithNotepad);
        connect(copyPathAction, &QAction::triggered, this, &Widget::onCopyFilePath);
        connect(removeAction, &QAction::triggered, this, &Widget::onRemoveSelected);
    }
    else if (selectedCount > 1) {
        QAction* removeAction = menu.addAction(
            tr("Remove %1 Selected Files" /* "移除选中的 %1 个文件" */).arg(selectedCount));
        connect(removeAction, &QAction::triggered, this, &Widget::onRemoveSelected);
    }

    if (!menu.isEmpty()) {
        menu.exec(ui_fileTable->mapToGlobal(pos));
    }
}

void Widget::onSetUniformOutEncode()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Set Uniform Output Encoding" /* "统一设置输出编码" */));
    dialog.setMinimumSize(300, 150);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);

    QLabel* label = new QLabel(tr("Please select output encoding:" /* "请选择输出编码：" */), &dialog);
    QComboBox* comboBox = ComboxDelegate::createEncodeComboBox(&dialog, true);

    QHBoxLayout* btnLayout = new QHBoxLayout;
    QPushButton* okBtn = new QPushButton(tr("OK" /* "确定" */), &dialog);
    QPushButton* cancelBtn = new QPushButton(tr("Cancel" /* "取消" */), &dialog);

    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);

    layout->addWidget(label);
    layout->addWidget(comboBox);
    layout->addLayout(btnLayout);

    connect(okBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) {
        applyUniformOutput(comboBox->currentText());
    }
}

void Widget::onSetSelectedEncode()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Set File Encoding" /* "设置文件编码" */));
    dialog.setMinimumSize(300, 150);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);

    QLabel* label = new QLabel(tr("Please select file encoding:" /* "请选择文件编码：" */), &dialog);
    QComboBox* comboBox = ComboxDelegate::createEncodeComboBox(&dialog);
    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);

    layout->addWidget(label);
    layout->addWidget(comboBox);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) {
        QString selectedEncoding = comboBox->currentText();
        QModelIndexList selectedIndexes = ui_fileTable->selectionModel()->selectedIndexes();
        QSet<int> rows;
        for (const QModelIndex& index : selectedIndexes) {
            rows.insert(index.row());
        }
        // 没有选中任何单元格时作用于全部行（表头菜单入口）
        QVector<int> targets;
        if (rows.isEmpty()) {
            for (int row = 0; row < ui_fileModel->rowCount(); ++row) {
                targets.append(row);
            }
        }
        else {
            for (int row : rows) {
                targets.append(row);
            }
        }

        for (int row : targets) {
            QStandardItem* item = ui_fileModel->item(row, COL_ENCODE);
            if (item) {
                item->setText(selectedEncoding);
            }
            QStandardItem* outItem = ui_fileModel->item(row, COL_OUT_ENCODE);
            const QString out = outItem ? outItem->text() : QString();
            setRowStatus(row, selectedEncoding == out ? StatusSkipped : StatusPending);
        }
        updateStatusBar();
        updateActionStates();
    }
}

void Widget::onSetSelectedOutEncode()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Set Output Encoding" /* "设置输出编码" */));
    dialog.setMinimumSize(300, 150);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);

    QLabel* label = new QLabel(tr("Please select output encoding:" /* "请选择输出编码：" */), &dialog);
    QComboBox* comboBox = ComboxDelegate::createEncodeComboBox(&dialog, true);
    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);

    layout->addWidget(label);
    layout->addWidget(comboBox);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) {
        QString selectedEncoding = comboBox->currentText();
        QModelIndexList selectedIndexes = ui_fileTable->selectionModel()->selectedIndexes();
        QSet<int> rows;
        for (const QModelIndex& index : selectedIndexes) {
            rows.insert(index.row());
        }
        QVector<int> targets;
        if (rows.isEmpty()) {
            for (int row = 0; row < ui_fileModel->rowCount(); ++row) {
                targets.append(row);
            }
        }
        else {
            for (int row : rows) {
                targets.append(row);
            }
        }

        for (int row : targets) {
            QStandardItem* item = ui_fileModel->item(row, COL_OUT_ENCODE);
            if (item) {
                item->setText(selectedEncoding);
            }
            QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
            if (rowStatus(row) != StatusUnknown && fromItem) {
                setRowStatus(row, fromItem->text() == selectedEncoding ? StatusSkipped : StatusPending);
            }
        }
        updateStatusBar();
        updateActionStates();
    }
}

void Widget::onOpenFileLocation()
{
    QModelIndex index = ui_fileTable->selectionModel()->currentIndex();
    if (!index.isValid()) {
        return;
    }
    QStandardItem* fullPathItem = ui_fileModel->item(index.row(), COL_FULLPATH);
    if (!fullPathItem) {
        return;
    }

    QString filePath = fullPathItem->text();

#ifdef Q_OS_WIN
    // Windows: 在资源管理器中选中该文件
    QProcess::startDetached("explorer.exe",
                            QStringList() << "/select," << QDir::toNativeSeparators(filePath));
#else
    QFileInfo fileInfo(filePath);
    QDesktopServices::openUrl(QUrl::fromLocalFile(fileInfo.absolutePath()));
#endif
}

void Widget::onOpenWithNotepad()
{
    QModelIndex index = ui_fileTable->selectionModel()->currentIndex();
    if (!index.isValid()) {
        return;
    }
    QStandardItem* fullPathItem = ui_fileModel->item(index.row(), COL_FULLPATH);
    if (!fullPathItem) {
        return;
    }

    // 使用系统默认程序打开（跨平台）
    QDesktopServices::openUrl(QUrl::fromLocalFile(fullPathItem->text()));
}

void Widget::onCopyFilePath()
{
    QModelIndexList selectedIndexes = ui_fileTable->selectionModel()->selectedIndexes();
    QSet<int> rows;
    for (const QModelIndex& index : selectedIndexes) {
        rows.insert(index.row());
    }
    if (rows.isEmpty()) {
        QModelIndex index = ui_fileTable->selectionModel()->currentIndex();
        if (index.isValid()) {
            rows.insert(index.row());
        }
    }

    QVector<int> sorted;
    for (int row : rows) {
        sorted.append(row);
    }
    std::sort(sorted.begin(), sorted.end());

    QStringList paths;
    for (int row : sorted) {
        QStandardItem* item = ui_fileModel->item(row, COL_FULLPATH);
        if (item) {
            paths.append(item->text());
        }
    }

    if (!paths.isEmpty()) {
        QApplication::clipboard()->setText(paths.join("\n"));
        updateStatusBar();
    }
}

void Widget::onRemoveSelected()
{
    QModelIndexList selectedIndexes = ui_fileTable->selectionModel()->selectedIndexes();

    // 从后往前删除，避免索引变化
    std::set<int> rows;
    for (const QModelIndex& index : selectedIndexes) {
        rows.insert(index.row());
    }
    for (auto it = rows.rbegin(); it != rows.rend(); it++) {
        ui_fileModel->removeRow(*it);
    }
    updateStatusBar();
    updateActionStates();
}

QString Widget::askUnknownEncoding(int count)
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Set Encoding for Unknown Files" /* "为未知编码文件设置编码" */));
    dialog.setMinimumSize(400, 190);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);

    QLabel* label = new QLabel(
        tr("%1 file(s) have unknown encoding and will be skipped.\nSelect their source encoding to include them:" /* "有 %1 个文件的编码未知，将被跳过。\n请选择它们的源编码以一并转换：" */)
            .arg(count),
        &dialog);
    label->setWordWrap(true);

    QComboBox* comboBox = new QComboBox(&dialog);
    comboBox->addItems({"UTF-8", "GBK", "GB18030", "GB2312", "Big5", "ISO-8859-1", "Shift_JIS", "EUC-KR", "EUC-JP"});

    QHBoxLayout* btnLayout = new QHBoxLayout;
    QPushButton* okBtn = new QPushButton(tr("Apply" /* "应用" */), &dialog);
    QPushButton* skipBtn = new QPushButton(tr("Skip Them" /* "跳过" */), &dialog);
    okBtn->setDefault(true);

    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(skipBtn);

    layout->addWidget(label);
    layout->addWidget(comboBox);
    layout->addLayout(btnLayout);

    connect(okBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(skipBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) {
        return comboBox->currentText();
    }
    return QString();
}

void Widget::recordFailure(const QString& filePath, const QString& reason)
{
    m_failures.append(qMakePair(filePath, reason));
}

QString Widget::failureReport() const
{
    QStringList lines;
    for (const auto& failure : m_failures) {
        lines.append(QString("%1  —  %2").arg(failure.first, failure.second));
    }
    return lines.join("\n");
}

// ==================== 文件扫描相关的槽 ====================

void Widget::onFileScanProgress(int currentCount, const QString& currentFile)
{
    if (m_progressDialog) {
        updateProgressDialog(currentCount, 0, tr("Scanning: %1" /* "正在扫描：%1" */).arg(currentFile));
    }
}

void Widget::onFileScanCompleted(const QStringList& files)
{
    hideProgressDialog();
    setUiBusy(false);

    if (files.isEmpty()) {
        if (m_cancelFlag.loadRelaxed() != 0) {
            QMessageBox::information(this, tr("Info" /* "提示" */),
                                     tr("File scanning was cancelled." /* "文件扫描已取消。" */));
        }
        else {
            QMessageBox::information(this, tr("Info" /* "提示" */),
                                     tr("No files found matching the selected types." /* "未找到匹配所选类型的文件。" */));
        }
        return;
    }

    // 过滤已在列表中的文件，避免重复
    QStringList fresh;
    int duplicates = 0;
    for (const QString& f : files) {
        if (isDuplicatePath(f)) {
            duplicates++;
            continue;
        }
        fresh.append(f);
    }

    if (fresh.isEmpty()) {
        QMessageBox::information(this, tr("Info" /* "提示" */),
            tr("All %1 matching file(s) are already in the list." /* "匹配到的 %1 个文件都已在列表中。" */)
                .arg(duplicates));
        return;
    }

    resetProgressDialog();
    startEncodingDetection(fresh);
}

void Widget::onFileScanError(const QString& error)
{
    hideProgressDialog();
    setUiBusy(false);
    QMessageBox::critical(this, tr("Error" /* "错误" */), error);
}

// ==================== 编码检测相关的槽 ====================

void Widget::onEncodingDetected(const FileEncodingResult& result)
{
    const QString defaultOut = uniformOutputEncoding();
    const QString outEncode = defaultOut.isEmpty() ? QStringLiteral("UTF-8") : defaultOut;
    const bool unknown = (result.encoding.isEmpty() || result.encoding == QLatin1String("unknow"));

    QList<QStandardItem*> items;
    items.append(new QStandardItem(QFileInfo(result.filePath).fileName()));
    items.back()->setToolTip(result.filePath);

    items.append(new QStandardItem(formatSize(result.fileSize)));
    items[1]->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

    items.append(new QStandardItem(unknown ? tr("Unknown" /* "未知" */) : result.encoding));
    items.append(new QStandardItem(outEncode));

    QStandardItem* statusItem = new QStandardItem();
    statusItem->setTextAlignment(Qt::AlignCenter);
    items.append(statusItem);

    items.append(new QStandardItem(result.filePath));

    ui_fileModel->appendRow(items);
    const int row = ui_fileModel->rowCount() - 1;

    if (unknown) {
        setRowStatus(row, StatusUnknown);
    }
    else if (result.encoding == outEncode) {
        setRowStatus(row, StatusSkipped);
    }
    else {
        setRowStatus(row, StatusPending);
    }

    // 更新进度
    m_processedFiles++;
    if (m_progressDialog) {
        updateProgressDialog(m_processedFiles, m_totalFilesToProcess,
                             tr("Detecting: %1" /* "正在检测：%1" */).arg(QFileInfo(result.filePath).fileName()));
    }

    if (m_processedFiles >= m_totalFilesToProcess) {
        hideProgressDialog();
        m_cancelFlag.storeRelaxed(0);
        setUiBusy(false);
        updateStatusBar();
        updateActionStates();
    }
}

void Widget::onEncodingDetectError(const QString& filePath, const QString& error)
{
    qDebug() << "Encoding detection error for file:" << filePath << error;

    // 读取失败的文件也要出现在列表里，否则用户不知道漏了谁
    const QString defaultOut = uniformOutputEncoding();
    const QString outEncode = defaultOut.isEmpty() ? QStringLiteral("UTF-8") : defaultOut;

    QList<QStandardItem*> items;
    items.append(new QStandardItem(QFileInfo(filePath).fileName()));
    items.back()->setToolTip(filePath);
    items.append(new QStandardItem("-"));
    items[1]->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    items.append(new QStandardItem(tr("Unreadable" /* "无法读取" */)));
    items.append(new QStandardItem(outEncode));

    QStandardItem* statusItem = new QStandardItem();
    statusItem->setTextAlignment(Qt::AlignCenter);
    items.append(statusItem);
    items.append(new QStandardItem(filePath));

    ui_fileModel->appendRow(items);
    const int row = ui_fileModel->rowCount() - 1;
    setRowStatus(row, StatusFailed);
    recordFailure(filePath, error);

    m_processedFiles++;
    if (m_processedFiles >= m_totalFilesToProcess) {
        hideProgressDialog();
        m_cancelFlag.storeRelaxed(0);
        setUiBusy(false);
        updateStatusBar();
        updateActionStates();
    }
}

// ==================== 文件转换相关的槽 ====================

void Widget::onFileConvertProgress(int successCount, int failCount, const QString& currentFile)
{
    m_conversionSuccessCount += successCount;
    m_conversionFailCount += failCount;

    // 标记当前文件对应行的状态
    for (int row = 0; row < ui_fileModel->rowCount(); ++row) {
        QStandardItem* pathItem = ui_fileModel->item(row, COL_FULLPATH);
        if (!pathItem || pathItem->text() != currentFile) {
            continue;
        }
        if (successCount > 0) {
            setRowStatus(row, StatusDone);
        }
        else if (failCount > 0) {
            setRowStatus(row, StatusFailed);
        }
        break;
    }

    if (m_progressDialog) {
        updateProgressDialog(m_conversionSuccessCount + m_conversionFailCount,
                             m_totalFilesToProcess,
                             tr("Converting: %1" /* "正在转换：%1" */).arg(QFileInfo(currentFile).fileName()));
    }

    if (m_conversionSuccessCount + m_conversionFailCount >= m_totalFilesToProcess) {
        hideProgressDialog();
        setUiBusy(false);

        QString message = tr("Conversion completed:" /* "转换完成：" */) + "\n";
        message += tr("Success: %1 file(s)" /* "成功：%1 个文件" */).arg(m_conversionSuccessCount) + "\n";
        message += tr("Failed: %1 file(s)" /* "失败：%1 个文件" */).arg(m_conversionFailCount);

        if (!m_failures.isEmpty()) {
            message += "\n\n";
            message += tr("Failed files:" /* "失败文件：" */) + "\n";
            message += failureReport();
        }

        QMessageBox box(this);
        box.setWindowTitle(tr("Conversion Result" /* "转换结果" */));
        box.setIcon(m_failures.isEmpty() ? QMessageBox::Information : QMessageBox::Warning);
        box.setText(message);
        box.setTextInteractionFlags(Qt::TextSelectableByMouse);

        QPushButton* copyBtn = nullptr;
        if (!m_failures.isEmpty()) {
            copyBtn = box.addButton(tr("Copy Report" /* "复制报告" */), QMessageBox::ActionRole);
        }
        box.addButton(QMessageBox::Ok);
        box.exec();
        if (copyBtn && box.clickedButton() == copyBtn) {
            QApplication::clipboard()->setText(message);
        }

        m_cancelFlag.storeRelaxed(0);
        updateStatusBar();
        updateActionStates();
    }
}

void Widget::onFileConvertCompleted(int successCount, int failCount)
{
    // 不再使用此信号，改用onFileConvertProgress中的计数器判断完成
    Q_UNUSED(successCount)
    Q_UNUSED(failCount)
}

void Widget::onFileConvertError(const QString& filePath, const QString& error)
{
    qDebug() << "File conversion error for file:" << filePath << error;
    recordFailure(filePath, error);
}

// ==================== 进度对话框相关方法 ====================

void Widget::onProgressDialogCanceled()
{
    m_cancelFlag.storeRelaxed(1);
}

void Widget::showProgressDialog(const QString& title)
{
    if (!m_progressDialog) {
        m_progressDialog = new QProgressDialog(this);
        m_progressDialog->setWindowModality(Qt::WindowModal);
        m_progressDialog->setCancelButtonText(tr("Cancel" /* "取消" */));
        m_progressDialog->setMinimumDuration(0);
        m_progressDialog->setRange(0, 0);  // 初始设置为无限模式
        connect(m_progressDialog, &QProgressDialog::canceled, this, &Widget::onProgressDialogCanceled);
    }

    m_progressDialog->setWindowTitle(title);
    m_progressDialog->setLabelText(QString());
    m_progressDialog->setValue(0);
    m_progressDialog->show();
}

void Widget::hideProgressDialog()
{
    if (m_progressDialog) {
        m_progressDialog->hide();
    }
}

void Widget::updateProgressDialog(int value, int maximum, const QString& status)
{
    if (m_progressDialog) {
        m_progressDialog->setRange(0, maximum);
        m_progressDialog->setValue(value);
        m_progressDialog->setLabelText(status);
    }
}

void Widget::resetProgressDialog()
{
    m_processedFiles = 0;
    m_conversionSuccessCount = 0;
    m_conversionFailCount = 0;
    m_failures.clear();
    m_cancelFlag.storeRelaxed(0);
}

void Widget::updateStatusBar()
{
    int total = ui_fileModel ? ui_fileModel->rowCount() : 0;
    int pending = 0, skipped = 0, done = 0, failed = 0, unknown = 0;
    for (int row = 0; row < total; ++row) {
        switch (rowStatus(row)) {
        case StatusSkipped: ++skipped; break;
        case StatusDone:    ++done;    break;
        case StatusFailed:  ++failed;  break;
        case StatusUnknown: ++unknown; break;
        default:            ++pending; break;
        }
    }

    int selectedRows = 0;
    if (ui_fileTable && ui_fileTable->selectionModel()) {
        QSet<int> rows;
        const auto indexes = ui_fileTable->selectionModel()->selectedIndexes();
        for (const auto& index : indexes) {
            rows.insert(index.row());
        }
        selectedRows = rows.size();
    }

    QString text = tr("Total: %1" /* "共 %1 个" */).arg(total);
    text += "   ·   " + tr("To convert: %1" /* "待转换 %1" */).arg(pending);
    if (skipped > 0) {
        text += "   ·   " + tr("No change: %1" /* "无需转换 %1" */).arg(skipped);
    }
    if (unknown > 0) {
        text += "   ·   " + tr("Unknown: %1" /* "未知编码 %1" */).arg(unknown);
    }
    if (done > 0) {
        text += "   ·   " + tr("Converted: %1" /* "已转换 %1" */).arg(done);
    }
    if (failed > 0) {
        text += "   ·   " + tr("Failed: %1" /* "失败 %1" */).arg(failed);
    }
    if (selectedRows > 0) {
        text += "   ·   " + tr("Selected: %1" /* "已选中 %1" */).arg(selectedRows);
    }

    if (ui_statusBar) {
        ui_statusBar->setText(text);
    }
}

void Widget::updateActionStates()
{
    const int total = ui_fileModel ? ui_fileModel->rowCount() : 0;
    const bool hasFiles = total > 0;

    if (ui_clearList) {
        ui_clearList->setEnabled(hasFiles && !m_busy);
    }
    if (ui_ConvertTo) {
        ui_ConvertTo->setEnabled(hasFiles && !m_busy);
    }
    if (ui_fileSelect) {
        ui_fileSelect->setEnabled(!m_busy);
    }
    if (ui_dirSelect) {
        ui_dirSelect->setEnabled(!m_busy);
    }
    if (ui_uniformOut) {
        ui_uniformOut->setEnabled(hasFiles && !m_busy);
    }
}

void Widget::setUiBusy(bool busy)
{
    m_busy = busy;
    // 忙时锁表，避免用户以为中途编辑会生效
    if (ui_fileTable) {
        ui_fileTable->setEditTriggers(
            busy ? QAbstractItemView::NoEditTriggers
                 : (QAbstractItemView::DoubleClicked
                    | QAbstractItemView::SelectedClicked
                    | QAbstractItemView::EditKeyPressed));
    }
    updateActionStates();
}

// ==================== 多线程任务方法 ====================

void Widget::startFileScanning(const QString& dirPath, const QStringList& extensions)
{
    resetProgressDialog();
    showProgressDialog(tr("Scanning Files" /* "正在扫描文件" */));
    setUiBusy(true);

    FileScanWorker* worker = new FileScanWorker(dirPath, extensions, &m_cancelFlag);
    connect(worker, &FileScanWorker::progressUpdated, this, &Widget::onFileScanProgress);
    connect(worker, &FileScanWorker::scanCompleted, this, &Widget::onFileScanCompleted);
    connect(worker, &FileScanWorker::scanError, this, &Widget::onFileScanError);

    m_threadPool->start(worker);
}

void Widget::startEncodingDetection(const QStringList& files)
{
    if (files.isEmpty()) {
        return;
    }

    resetProgressDialog();
    m_totalFilesToProcess = files.size();
    m_processedFiles = 0;

    // 检测期间关闭排序，避免逐行插入触发重排
    ui_fileTable->setSortingEnabled(false);

    showProgressDialog(tr("Detecting Encodings" /* "正在检测编码" */));
    setUiBusy(true);

    if (m_progressDialog) {
        m_progressDialog->setRange(0, m_totalFilesToProcess);
        m_progressDialog->setValue(0);
        m_progressDialog->setLabelText(tr("Starting detection..." /* "开始检测..." */));
        QApplication::processEvents();
    }

    // 启动多个EncodingDetectWorker并行处理
    for (const QString& filePath : files) {
        EncodingDetectWorker* worker = new EncodingDetectWorker(filePath, &m_cancelFlag);
        connect(worker, &EncodingDetectWorker::resultReady, this, &Widget::onEncodingDetected);
        connect(worker, &EncodingDetectWorker::errorOccurred, this, &Widget::onEncodingDetectError);
        m_threadPool->start(worker);
    }
}

void Widget::startFileConversion()
{
    const int total = ui_fileModel->rowCount();
    if (total == 0) {
        QMessageBox::information(this, tr("Info" /* "提示" */),
                                 tr("The list is empty. Add files first." /* "列表为空，请先添加文件。" */));
        return;
    }

    // 统计需要转换的文件
    QList<QPair<int, QString>> filesToConvert;
    QList<int> unknownRows;

    for (int row = 0; row < total; ++row) {
        QString fromEncoding = ui_fileModel->item(row, COL_ENCODE)->text();
        QString toEncoding = ui_fileModel->item(row, COL_OUT_ENCODE)->text();
        QString filePath = ui_fileModel->item(row, COL_FULLPATH)->text();

        // 未知编码先收集，稍后统一询问
        if (rowStatus(row) == StatusUnknown || fromEncoding == tr("Unknown" /* "未知" */)) {
            unknownRows.append(row);
            continue;
        }

        if (fromEncoding == toEncoding) {
            setRowStatus(row, StatusSkipped);
            continue;
        }

        filesToConvert.append(qMakePair(row, filePath));
    }

    // 未知编码文件：统一询问一次源编码，而不是静默跳过
    if (!unknownRows.isEmpty()) {
        const QString guessed = askUnknownEncoding(unknownRows.size());
        if (!guessed.isEmpty()) {
            for (int row : unknownRows) {
                QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
                if (fromItem) {
                    fromItem->setText(guessed);
                }
                QStandardItem* outItem = ui_fileModel->item(row, COL_OUT_ENCODE);
                const QString toEncoding = outItem ? outItem->text() : QString();
                if (guessed == toEncoding) {
                    setRowStatus(row, StatusSkipped);
                }
                else {
                    setRowStatus(row, StatusPending);
                    QStandardItem* pathItem = ui_fileModel->item(row, COL_FULLPATH);
                    filesToConvert.append(qMakePair(row, pathItem ? pathItem->text() : QString()));
                }
            }
        }
        else {
            for (int row : unknownRows) {
                setRowStatus(row, StatusUnknown);
            }
        }
    }

    if (filesToConvert.isEmpty()) {
        updateStatusBar();
        if (!unknownRows.isEmpty()) {
            QMessageBox::information(this, tr("Info" /* "提示" */),
                tr("No files were converted. %1 file(s) still have unknown encoding." /* "没有转换任何文件，仍有 %1 个文件编码未知。" */)
                    .arg(unknownRows.size()));
        }
        else {
            QMessageBox::information(this, tr("Info" /* "提示" */),
                                     tr("No files need to be converted." /* "没有需要转换的文件。" */));
        }
        return;
    }

    // 询问是否备份
    QMessageBox::StandardButton reply;
    reply = QMessageBox::question(this, tr("Backup" /* "备份" */),
                                 tr("Found %1 file(s) to convert.\nDo you want to create backup files (.bak) before conversion?" /* "找到 %1 个文件需要转换。\n是否在转换前创建备份文件（.bak）？" */)
                                 .arg(filesToConvert.size()),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    bool needBackup = (reply == QMessageBox::Yes);

    // 重置进度并开始转换
    resetProgressDialog();
    m_totalFilesToProcess = filesToConvert.size();
    m_conversionSuccessCount = 0;
    m_conversionFailCount = 0;

    showProgressDialog(tr("Converting Files" /* "正在转换文件" */));
    setUiBusy(true);

    if (m_progressDialog) {
        m_progressDialog->setRange(0, m_totalFilesToProcess);
        m_progressDialog->setValue(0);
        m_progressDialog->setLabelText(tr("Starting conversion..." /* "开始转换..." */));
        QApplication::processEvents();
    }

    // 启动多个FileConvertWorker并行处理
    for (const auto& filePair : filesToConvert) {
        int row = filePair.first;
        QString filePath = filePair.second;
        QString fromEncoding = ui_fileModel->item(row, COL_ENCODE)->text();
        QString toEncoding = ui_fileModel->item(row, COL_OUT_ENCODE)->text();

        FileConvertWorker* worker = new FileConvertWorker(filePath, fromEncoding, toEncoding, needBackup, &m_cancelFlag);
        connect(worker, &FileConvertWorker::progressUpdated, this, &Widget::onFileConvertProgress);
        connect(worker, &FileConvertWorker::conversionError, this, &Widget::onFileConvertError);
        m_threadPool->start(worker);
    }
}