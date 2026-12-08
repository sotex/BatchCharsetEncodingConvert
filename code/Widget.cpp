#include "Widget.hpp"
#include "CharsetDetector.hpp"
#include "ComboxDelegate.hpp"
#include "FileScanWorker.hpp"
#include "EncodingDetectWorker.hpp"
#include "FileConvertWorker.hpp"
#include "BackupUtil.hpp"
#include "EncodingNames.hpp"
#include "PreviewDialog.hpp"
#include "ReportWriter.hpp"
#include "CharLossScanner.hpp"
#include "RestoreWorker.hpp"

#include <QHeaderView>
#include <QStandardItemModel>
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QTableView>
#include <QAbstractItemView>
#include <QMenu>
#include <QComboBox>
#include <QLabel>
#include <QAction>
#include <QLineEdit>
#include <QCheckBox>
#include <QShortcut>
#include <QSettings>
#include <QSet>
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
#include <QColor>
#include <QVector>
#include <QPair>
#include <QDesktopServices>
#include <QUrl>
#include <QProcess>
#include <QModelIndexList>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QCloseEvent>
#include <algorithm>

namespace {

// 视图上挂过滤代理：按关键字（文件名 / 完整路径）与状态筛选，且不改变源模型行号
class FileFilterProxyModel : public QSortFilterProxyModel
{
public:
    explicit FileFilterProxyModel(QObject* parent = nullptr)
        : QSortFilterProxyModel(parent)
        , m_status(-1)
    {
    }

    void setStatusFilter(int status)
    {
        m_status = status;
        refresh();
    }

    void setTextFilter(const QString& text)
    {
        m_text = text.trimmed();
        refresh();
    }

    // invalidateFilter() 是 protected，对外暴露一层
    void refresh() { invalidateFilter(); }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
    {
        Q_UNUSED(sourceParent)

        const QStandardItemModel* model = qobject_cast<const QStandardItemModel*>(sourceModel());
        if (!model) {
            return true;
        }

        if (!m_text.isEmpty()) {
            const QStandardItem* nameItem = model->item(sourceRow, Widget::COL_NAME);
            const QStandardItem* pathItem = model->item(sourceRow, Widget::COL_FULLPATH);
            const QString name = nameItem ? nameItem->text() : QString();
            const QString path = pathItem ? pathItem->text() : QString();
            if (!name.contains(m_text, Qt::CaseInsensitive)
                && !path.contains(m_text, Qt::CaseInsensitive)) {
                return false;
            }
        }

        if (m_status >= 0) {
            const QStandardItem* statusItem = model->item(sourceRow, Widget::COL_STATUS);
            const int status = statusItem ? statusItem->data(Qt::UserRole).toInt()
                                          : int(Widget::StatusPending);
            if (status != m_status) {
                return false;
            }
        }

        return true;
    }

private:
    int     m_status;
    QString m_text;
};

// 路径归一化：Windows 下大小写不敏感
QString normalizedPath(const QString& filePath)
{
    QString p = QDir::cleanPath(QFileInfo(filePath).absoluteFilePath());
#ifdef Q_OS_WIN
    p = p.toLower();
#endif
    return p;
}

} // namespace

Widget::Widget(QWidget* parent)
    : QWidget(parent)
    , ui_fileTable(nullptr)
    , ui_fileModel(nullptr)
    , ui_proxyModel(nullptr)
    , ui_fileSelect(nullptr)
    , ui_dirSelect(nullptr)
    , ui_clearList(nullptr)
    , ui_ConvertTo(nullptr)
    , ui_Exit(nullptr)
    , ui_uniformOut(nullptr)
    , ui_backup(nullptr)
    , ui_search(nullptr)
    , ui_statusFilter(nullptr)
    , ui_preview(nullptr)
    , ui_restore(nullptr)
    , ui_export(nullptr)
    , ui_statusBar(nullptr)
    , m_busy(false)
    , m_fromDrop(false)
    , m_threadPool(nullptr)
    , m_cancelFlag(QSharedPointer<QAtomicInt>::create(0))
    , m_progressDialog(nullptr)
    , m_totalFilesToProcess(0)
    , m_processedFiles(0)
    , m_conversionSuccessCount(0)
    , m_conversionFailCount(0)
    , m_finishedTaskCount(0)
    , m_jobEpoch(0)
    , m_rowIndexValid(false)
    , m_lossScanFlag(QSharedPointer<QAtomicInt>::create(0))
    , m_lastEtaUpdateMs(0)
    , m_restoreFlag(QSharedPointer<QAtomicInt>::create(0))
    , m_restoreSuccess(0)
    , m_restoreFailedCount(0)
{
    this->setWindowTitle(tr("Batch Charset Encoding Conversion" /* "批量字符集编码转换" */));
    this->setMinimumSize(760, 460);

    // 允许把文件 / 文件夹直接拖进窗口
    setAcceptDrops(true);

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
    ui_statusBar->setToolTip(tr("Double-click a file name to open it with the default app." /* "双击文件名可用默认程序打开。" */));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    layout->addWidget(ui_fileTable, 1);
    layout->addWidget(ui_statusBar);
    setLayout(layout);

    // 初始化工具栏与按钮（插入到表格上方）
    initToolBar();
    initFilterBar();
    initShortcuts();

    // 还原上次的窗口几何、列宽、输出编码等
    loadSettings();

    connect(ui_fileTable->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &Widget::onSelectionChanged);

    updateStatusBar();
    updateActionStates();

}

Widget::~Widget() {}

// ==================== 界面构建 ====================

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

    // 过滤代理：搜索关键字 + 状态筛选
    ui_proxyModel = new FileFilterProxyModel(this);
    ui_proxyModel->setSourceModel(ui_fileModel);
    ui_proxyModel->setDynamicSortFilter(true);

    ui_fileTable = new QTableView(this);
    ui_fileTable->setModel(ui_proxyModel);

    // 表格不接管文件拖放，让事件冒泡到主窗口统一处理
    ui_fileTable->setAcceptDrops(false);
    ui_fileTable->viewport()->setAcceptDrops(false);

    ui_fileTable->setEditTriggers(QAbstractItemView::DoubleClicked
                                  | QAbstractItemView::SelectedClicked
                                  | QAbstractItemView::EditKeyPressed);
    ui_fileTable->setSelectionBehavior(QAbstractItemView::SelectItems);
    ui_fileTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui_fileTable->setAlternatingRowColors(true);
    ui_fileTable->verticalHeader()->setVisible(false);
    ui_fileTable->setWordWrap(false);

    // 排序交给代理，用户点表头即可按列排；批量插入期间会临时关闭
    ui_fileTable->setSortingEnabled(true);

    ui_fileTable->setItemDelegateForColumn(COL_ENCODE, new ComboxDelegate(this, false));
    ui_fileTable->setItemDelegateForColumn(COL_OUT_ENCODE, new ComboxDelegate(this, true));

    // 表头右键菜单
    QHeaderView* headerView = ui_fileTable->horizontalHeader();
    headerView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(headerView, &QHeaderView::customContextMenuRequested, this, &Widget::onHeaderContextMenu);

    // 数据行右键菜单
    ui_fileTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui_fileTable, &QTableView::customContextMenuRequested, this, &Widget::onTableContextMenu);

    // 双击文件名直接用默认程序打开：比先右键再选菜单快得多
    connect(ui_fileTable, &QTableView::doubleClicked, this, [this](const QModelIndex& index) {
        if (!index.isValid() || index.column() != COL_NAME) {
            return;
        }
        const QModelIndex source = ui_proxyModel->mapToSource(index);
        QStandardItem* pathItem = ui_fileModel->item(source.row(), COL_FULLPATH);
        if (pathItem) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(pathItem->text()));
        }
    });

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

void Widget::initToolBar()
{
    // 初始化按钮
    ui_fileSelect = new QPushButton(tr("Add Files..." /* "添加文件..." */), this);
    ui_fileSelect->setToolTip(tr("Add one or more text files to the list (Ctrl+O)" /* "向列表中添加一个或多个文本文件（Ctrl+O）" */));
    connect(ui_fileSelect, &QPushButton::clicked, this, &Widget::fileSelectSlot);

    ui_dirSelect = new QPushButton(tr("Add Folder..." /* "添加文件夹..." */), this);
    ui_dirSelect->setToolTip(tr("Scan a folder recursively and add matching files (Ctrl+Shift+O)" /* "递归扫描文件夹并添加匹配的文件（Ctrl+Shift+O）" */));
    connect(ui_dirSelect, &QPushButton::clicked, this, &Widget::dirSelectSlot);

    ui_clearList = new QPushButton(tr("Clear List" /* "清空列表" */), this);
    ui_clearList->setToolTip(tr("Remove all files from the list (Ctrl+L)" /* "移除列表中的全部文件（Ctrl+L）" */));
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

    // 备份选项：常驻控件，替代每次转换前的那次提问
    ui_backup = new QCheckBox(tr("Backup (.bak)" /* "备份（.bak）" */), this);
    ui_backup->setChecked(true);
    ui_backup->setToolTip(tr("Keep a copy of the original file before overwriting it" /* "覆盖前保留原始文件副本" */));

    ui_ConvertTo = new QPushButton(tr("Convert Now" /* "开始转换" */), this);
    ui_ConvertTo->setToolTip(tr("Convert all files that need conversion (Ctrl+Enter)" /* "转换所有需要转换的文件（Ctrl+Enter）" */));
    ui_ConvertTo->setDefault(true);
    connect(ui_ConvertTo, &QPushButton::clicked, this, &Widget::convertToSlot);

    ui_preview = new QPushButton(tr("Preview..." /* "预览..." */), this);
    ui_preview->setToolTip(tr("Check the result of the selected file before converting (Ctrl+P)" /* "转换前先查看选中文件的结果（Ctrl+P）" */));
    connect(ui_preview, &QPushButton::clicked, this, &Widget::onPreviewSelected);

    ui_restore = new QPushButton(tr("Undo Conversion" /* "撤销转换" */), this);
    ui_restore->setToolTip(tr("Restore the selected files from their .bak backup" /* "用 .bak 备份还原选中的文件" */));
    connect(ui_restore, &QPushButton::clicked, this, &Widget::onRestoreFromBackup);

    ui_export = new QPushButton(tr("Export Report..." /* "导出报告..." */), this);
    ui_export->setToolTip(tr("Save the current list with encodings and results as a CSV file" /* "把当前列表的编码与结果另存为 CSV 文件" */));
    connect(ui_export, &QPushButton::clicked, this, &Widget::onExportReport);

    ui_Exit = new QPushButton(tr("Exit" /* "退出" */), this);
    connect(ui_Exit, &QPushButton::clicked, this, &Widget::close);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    btnLayout->setSpacing(8);
    // 第一行只放"整体操作"：添加、清空、统一输出、备份、转换。
    // 针对选中行的操作放第二行，否则窄窗口下所有按钮都会被挤压到看不清文字。
    btnLayout->addWidget(ui_fileSelect);
    btnLayout->addWidget(ui_dirSelect);
    btnLayout->addWidget(ui_clearList);
    btnLayout->addStretch();
    btnLayout->addWidget(uniformLabel);
    btnLayout->addWidget(ui_uniformOut);
    btnLayout->addWidget(ui_backup);
    btnLayout->addWidget(ui_ConvertTo);
    btnLayout->addWidget(ui_Exit);

    QVBoxLayout* mainLayout = qobject_cast<QVBoxLayout*>(this->layout());
    if (mainLayout) {
        mainLayout->insertLayout(0, btnLayout);
    }
}

void Widget::initFilterBar()
{
    ui_search = new QLineEdit(this);
    ui_search->setPlaceholderText(tr("Filter by file name or path" /* "按文件名或路径筛选" */));
    ui_search->setClearButtonEnabled(true);
    ui_search->setToolTip(tr("Ctrl+F to focus, Esc to clear" /* "Ctrl+F 聚焦，Esc 清除" */));
    connect(ui_search, &QLineEdit::textChanged, this, &Widget::onFilterChanged);

    ui_statusFilter = new QComboBox(this);
    ui_statusFilter->addItem(tr("All statuses" /* "全部状态" */), -1);
    ui_statusFilter->addItem(tr("Ready" /* "待转换" */), int(StatusPending));
    ui_statusFilter->addItem(tr("No change" /* "无需转换" */), int(StatusSkipped));
    ui_statusFilter->addItem(tr("Needs encoding" /* "待指定编码" */), int(StatusUnknown));
    ui_statusFilter->addItem(tr("Converted" /* "已转换" */), int(StatusDone));
    ui_statusFilter->addItem(tr("Failed" /* "失败" */), int(StatusFailed));
    ui_statusFilter->setMinimumWidth(120);
    connect(ui_statusFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &Widget::onFilterChanged);

    QHBoxLayout* filterLayout = new QHBoxLayout();
    filterLayout->setSpacing(8);
    filterLayout->addWidget(ui_search, 1);
    filterLayout->addWidget(ui_statusFilter);

    // 针对"选中行"的操作放在这一行，和筛选控件同一栏，宽度不够时可以自然收缩
    filterLayout->addWidget(ui_preview);
    filterLayout->addWidget(ui_restore);
    filterLayout->addWidget(ui_export);

    QVBoxLayout* mainLayout = qobject_cast<QVBoxLayout*>(this->layout());
    if (mainLayout) {
        // 插到工具栏之后、表格之前
        mainLayout->insertLayout(1, filterLayout);
    }
}

void Widget::addShortcut(const QKeySequence& key, void (Widget::*slot)())
{
    QShortcut* sc = new QShortcut(key, this);
    sc->setContext(Qt::WindowShortcut);
    // 忙碌时按钮虽然被禁用，快捷键却是直接调槽函数的，能绕过 setEnabled。
    // 统一在这里拦一道，避免转换进行中又去清空列表 / 再来一次撤销。
    connect(sc, &QShortcut::activated, this, [this, slot]() {
        if (m_busy) {
            return;
        }
        (this->*slot)();
    });
}

void Widget::initShortcuts()
{
    addShortcut(QKeySequence::Open, &Widget::fileSelectSlot);                       // Ctrl+O
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")), &Widget::dirSelectSlot);
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), &Widget::convertToSlot); // Ctrl+Enter
    addShortcut(QKeySequence(QStringLiteral("Ctrl+L")), &Widget::onClearList);
    addShortcut(QKeySequence::Find, &Widget::focusSearchField);                      // Ctrl+F
    addShortcut(QKeySequence(QStringLiteral("Ctrl+P")), &Widget::onPreviewSelected);
    addShortcut(QKeySequence(QStringLiteral("Ctrl+E")), &Widget::onExportReport);
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Z")), &Widget::onRestoreFromBackup);

    // Delete 只在表格获得焦点时生效，避免抢走搜索框里的删除键
    QShortcut* del = new QShortcut(QKeySequence::Delete, ui_fileTable);
    del->setContext(Qt::WidgetWithChildrenShortcut);
    connect(del, &QShortcut::activated, this, &Widget::onRemoveSelected);

    // Esc 在搜索框内清空筛选
    QShortcut* esc = new QShortcut(QKeySequence(Qt::Key_Escape), ui_search);
    esc->setContext(Qt::WidgetShortcut);
    connect(esc, &QShortcut::activated, this, [this]() {
        ui_search->clear();
        ui_statusFilter->setCurrentIndex(0);
    });
}

void Widget::focusSearchField()
{
    ui_search->setFocus(Qt::ShortcutFocusReason);
    ui_search->selectAll();
}

// ==================== 设置持久化 ====================

void Widget::loadSettings()
{
    QSettings settings;

    m_lastDir        = settings.value(QStringLiteral("paths/lastDir")).toString();
    m_lastExtensions = settings.value(QStringLiteral("paths/extensions")).toStringList();
    m_lastTypeIndexes.clear();
    for (const QVariant& v : settings.value(QStringLiteral("paths/typeIndexes")).toList()) {
        m_lastTypeIndexes.append(v.toInt());
    }

    const QByteArray geometry = settings.value(QStringLiteral("ui/geometry")).toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
    else {
        resize(900, 600);
    }

    const QByteArray headerState = settings.value(QStringLiteral("ui/header")).toByteArray();
    if (!headerState.isEmpty()) {
        ui_fileTable->horizontalHeader()->restoreState(headerState);
    }

    ui_backup->setChecked(settings.value(QStringLiteral("ui/backup"), true).toBool());

    // 统一输出：记住上次选择，但仍保留首项占位
    const QString out = settings.value(QStringLiteral("ui/outputEncoding")).toString();
    if (!out.isEmpty()) {
        int index = ui_uniformOut->findText(out);
        if (index > 0) {
            ui_uniformOut->setCurrentIndex(index);
        }
    }
}

void Widget::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("ui/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("ui/header"),
                      ui_fileTable->horizontalHeader()->saveState());
    settings.setValue(QStringLiteral("ui/backup"), ui_backup->isChecked());
    settings.setValue(QStringLiteral("ui/outputEncoding"), uniformOutputEncoding());
    settings.setValue(QStringLiteral("paths/lastDir"), m_lastDir);
    settings.setValue(QStringLiteral("paths/extensions"), m_lastExtensions);
    QVariantList typeIndexes;
    for (int index : m_lastTypeIndexes) {
        typeIndexes.append(index);
    }
    settings.setValue(QStringLiteral("paths/typeIndexes"), typeIndexes);
}

void Widget::closeEvent(QCloseEvent* event)
{
    // 转换/检测进行中直接关窗口，QThreadPool 析构会等所有任务跑完，
    // 表现就是"点了关闭，程序卡住不退出"。这里先取消并丢弃排队任务。
    if (m_busy) {
        const auto reply = QMessageBox::question(
            this, tr("Exit" /* "退出" */),
            tr("A conversion or scan is still running. Stop it and exit?" /* "仍有转换或扫描在进行。要停止并退出吗？" */),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (reply != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }

    saveSettings();

    // 三个阶段各有独立标志，关闭时要全部置位，否则撤销任务会跑到 3 秒超时才放手
    if (m_lossScanFlag) { m_lossScanFlag->storeRelaxed(1); }
    if (m_restoreFlag)  { m_restoreFlag->storeRelaxed(1); }
    if (m_cancelFlag)   { m_cancelFlag->storeRelaxed(1); }
    if (m_threadPool) {
        // 还没开始的任务直接丢掉，正在跑的任务看到取消标志会很快返回
        m_threadPool->clear();
        m_threadPool->waitForDone(3000);
    }

    QWidget::closeEvent(event);
}

// ==================== 拖拽 ====================

void Widget::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void Widget::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void Widget::dropEvent(QDropEvent* event)
{
    if (!event->mimeData()->hasUrls()) {
        return;
    }

    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            paths.append(url.toLocalFile());
        }
    }

    event->acceptProposedAction();

    if (paths.isEmpty()) {
        return;
    }
    addPaths(paths);
}

void Widget::addPaths(const QStringList& paths)
{
    if (m_busy) {
        return;
    }

    // 拖拽入口：先清掉可能残留的取消标志与累积状态
    resetProgressDialog();
    m_pendingFiles.clear();
    m_pendingDirs.clear();
    m_fromDrop = true;

    for (const QString& path : paths) {
        QFileInfo info(path);
        if (info.isDir()) {
            m_pendingDirs.append(info.absoluteFilePath());
        }
        else if (info.isFile()) {
            m_pendingFiles.append(info.absoluteFilePath());
        }
    }

    if (!m_pendingDirs.isEmpty()) {
        startNextPendingDirScan();
    }
    else {
        flushPendingPaths();
    }
}

void Widget::startNextPendingDirScan()
{
    if (m_pendingDirs.isEmpty()) {
        m_fromDrop = false;
        flushPendingPaths();
        return;
    }

    const QString dir = m_pendingDirs.takeFirst();
    QStringList extensions = m_lastExtensions;
    if (extensions.isEmpty()) {
        extensions = allSupportedExtensions();
    }

    // 拖拽路径只扫描、不询问，扫描完成后回到 startNextPendingDirScan 继续下一个目录
    startFileScanning(dir, extensions);
}

void Widget::flushPendingPaths()
{
    QStringList unique;
    QSet<QString> seen;
    int duplicates = 0;

    for (const QString& file : m_pendingFiles) {
        const QString key = normalizedPath(file);
        if (seen.contains(key) || isDuplicatePath(file)) {
            ++duplicates;
            continue;
        }
        seen.insert(key);
        unique.append(file);
    }

    m_pendingFiles.clear();
    m_pendingDirs.clear();
    m_fromDrop = false;

    if (unique.isEmpty()) {
        if (duplicates > 0) {
            QMessageBox::information(this, tr("Info" /* "提示" */),
                tr("%1 dropped file(s) are already in the list." /* "拖入的 %1 个文件已在列表中。" */)
                    .arg(duplicates));
        }
        updateStatusBar();
        updateActionStates();
        return;
    }

    startEncodingDetection(unique);
}

// ==================== 筛选 ====================

void Widget::onFilterChanged()
{
    FileFilterProxyModel* proxy = static_cast<FileFilterProxyModel*>(ui_proxyModel);
    if (!proxy) {
        return;
    }

    proxy->setTextFilter(ui_search->text());
    proxy->setStatusFilter(ui_statusFilter->currentData().toInt());
    updateStatusBar();
}

void Widget::refreshFilterView()
{
    FileFilterProxyModel* proxy = static_cast<FileFilterProxyModel*>(ui_proxyModel);
    if (proxy) {
        proxy->refresh();
    }
    updateStatusBar();
}

// ==================== 选择与行映射 ====================

QVector<int> Widget::selectedSourceRows() const
{
    QVector<int> rows;
    if (!ui_fileTable || !ui_fileTable->selectionModel()) {
        return rows;
    }

    QSet<int> unique;
    for (const QModelIndex& index : ui_fileTable->selectionModel()->selectedIndexes()) {
        const QModelIndex source = ui_proxyModel->mapToSource(index);
        if (source.isValid()) {
            unique.insert(source.row());
        }
    }

    rows.reserve(unique.size());
    for (int row : unique) {
        rows.append(row);
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

int Widget::currentSourceRow() const
{
    if (!ui_fileTable) {
        return -1;
    }
    const QModelIndex current = ui_fileTable->selectionModel()->currentIndex();
    if (!current.isValid()) {
        return -1;
    }
    const QModelIndex source = ui_proxyModel->mapToSource(current);
    return source.isValid() ? source.row() : -1;
}

void Widget::removeSourceRows(QVector<int> rows)
{
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows) {
        if (row >= 0 && row < ui_fileModel->rowCount()) {
            ui_fileModel->removeRow(row);
        }
    }
    invalidateRowIndex();
    refreshFilterView();
    updateActionStates();
}

// ==================== 文件选择 ====================

void Widget::fileSelectSlot()
{
    const QString startDir = m_lastDir.isEmpty() ? QString() : m_lastDir;
    QStringList filenames = QFileDialog::getOpenFileNames(
        this, tr("Select Files" /* "选择文件" */), startDir);
    if (filenames.isEmpty()) {
        return;
    }

    m_lastDir = QFileInfo(filenames.first()).absolutePath();

    QStringList newFiles;
    int duplicates = 0;
    for (const QString& f : filenames) {
        if (isDuplicatePath(f)) {
            duplicates++;
            continue;
        }
        newFiles.append(f);
    }

    if (duplicates > 0) {
        QMessageBox::information(this, tr("Info" /* "提示" */),
            tr("%1 file(s) are already in the list and were skipped." /* "有 %1 个文件已在列表中，已跳过。" */)
                .arg(duplicates));
    }

    if (!newFiles.isEmpty()) {
        // 走异步检测通道：文件多时不会卡住界面
        resetProgressDialog();
        startEncodingDetection(newFiles);
        return;
    }

    updateStatusBar();
    updateActionStates();
}

QVector<QPair<QString, QStringList>> Widget::fileTypeCatalog()
{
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
    return fileTypes;
}

QStringList Widget::allSupportedExtensions()
{
    QStringList all;
    for (const auto& type : fileTypeCatalog()) {
        for (const QString& ext : type.second) {
            if (!all.contains(ext)) {
                all.append(ext);
            }
        }
    }
    return all;
}

void Widget::dirSelectSlot()
{
    // 选择文件夹
    const QString startDir = m_lastDir.isEmpty() ? QString() : m_lastDir;
    QString dirPath = QFileDialog::getExistingDirectory(this, tr("Select Folder" /* "选择文件夹" */), startDir);
    if (dirPath.isEmpty()) {
        return;
    }

    m_lastDir = dirPath;

    // 定义常用文本文件类型（格式：显示名称, 扩展名列表）
    const QVector<QPair<QString, QStringList>> fileTypes = fileTypeCatalog();

    // 创建文件类型选择对话框
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Select File Types" /* "选择文件类型" */));
    dialog.setMinimumSize(400, 500);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    // 创建列表框用于多选
    QListWidget* listWidget = new QListWidget(&dialog);
    listWidget->setSelectionMode(QAbstractItemView::MultiSelection);

    for (int i = 0; i < fileTypes.size(); ++i) {
        const auto& type = fileTypes.at(i);
        QListWidgetItem* item = new QListWidgetItem(type.first, listWidget);
        item->setData(Qt::UserRole, type.second);  // 存储扩展名列表
        // 按序号还原上次勾选；没有记录时默认全选
        const bool checked = m_lastTypeIndexes.isEmpty()
                             || m_lastTypeIndexes.contains(i);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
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
    m_lastTypeIndexes.clear();
    for (int i = 0; i < listWidget->count(); ++i) {
        QListWidgetItem* item = listWidget->item(i);
        if (item->checkState() == Qt::Checked) {
            QStringList extensions = item->data(Qt::UserRole).toStringList();
            selectedExtensions.append(extensions);
            m_lastTypeIndexes.append(i);
        }
    }

    if (selectedExtensions.isEmpty()) {
        QMessageBox::warning(this, tr("Warning" /* "警告" */),
                             tr("Please select at least one file type." /* "请至少选择一种文件类型。" */));
        return;
    }

    m_lastExtensions = selectedExtensions;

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
    // 去重与转换进度回查共用同一份索引：原来每加一个文件都扫全表，
    // 拖入上千个文件时是 O(n²)，在这里变成一次 O(n) 建表 + O(1) 查询。
    if (!m_rowIndexValid) {
        rebuildRowIndex();
    }
    return m_rowIndex.contains(normalizedPath(filePath));
}

void Widget::rebuildRowIndex() const
{
    m_rowIndex.clear();
    const int count = ui_fileModel ? ui_fileModel->rowCount() : 0;
    for (int row = 0; row < count; ++row) {
        QStandardItem* item = ui_fileModel->item(row, COL_FULLPATH);
        if (item) {
            // 同一个路径理论上不会出现两次（入列时已去重），保留先出现的行
            m_rowIndex.insert(normalizedPath(item->text()), row);
        }
    }
    m_rowIndexValid = true;
}

void Widget::invalidateRowIndex()
{
    m_rowIndexValid = false;
}

int Widget::rowForPath(const QString& filePath) const
{
    if (!m_rowIndexValid) {
        rebuildRowIndex();
    }
    return m_rowIndex.value(normalizedPath(filePath), -1);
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
    refreshFilterView();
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
    invalidateRowIndex();
    m_failures.clear();
    updateStatusBar();
    updateActionStates();
}

void Widget::onSelectionChanged()
{
    updateStatusBar();
    updateActionStates();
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
    else if (column == COL_NAME) {
        menu.addAction(tr("Copy Full Path" /* "复制完整路径" */), this, &Widget::onCopyFilePath);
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

    // 右键落在未选中的行上时，先切换选中，避免操作错行
    if (!ui_fileTable->selectionModel()->isSelected(index)) {
        ui_fileTable->selectRow(index.row());
    }

    const QVector<int> rows = selectedSourceRows();
    const int selectedCount = rows.size();
    if (selectedCount == 0) {
        return;
    }

    QSet<int> selectedColumns;
    for (const QModelIndex& idx : ui_fileTable->selectionModel()->selectedIndexes()) {
        selectedColumns.insert(idx.column());
    }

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
        QAction* previewAction = menu.addAction(tr("Preview Conversion" /* "预览转换结果" */));
        QAction* openLocationAction = menu.addAction(tr("Open Location" /* "打开所在位置" */));
        QAction* openDefaultAction = menu.addAction(tr("Open with Default App" /* "用默认程序打开" */));
        QAction* copyPathAction = menu.addAction(tr("Copy Full Path" /* "复制完整路径" */));
        menu.addSeparator();
        QAction* restoreAction = menu.addAction(tr("Undo Conversion" /* "撤销转换" */));
        QAction* removeAction = menu.addAction(tr("Remove" /* "移除" */));

        connect(previewAction, &QAction::triggered, this, &Widget::onPreviewSelected);
        connect(openLocationAction, &QAction::triggered, this, &Widget::onOpenFileLocation);
        connect(openDefaultAction, &QAction::triggered, this, &Widget::onOpenWithNotepad);
        connect(copyPathAction, &QAction::triggered, this, &Widget::onCopyFilePath);
        connect(restoreAction, &QAction::triggered, this, &Widget::onRestoreFromBackup);
        connect(removeAction, &QAction::triggered, this, &Widget::onRemoveSelected);

        // 没有备份就不给点：避免点了才弹"没有可用备份"
        const QString backup = ui_fileModel->item(rows.first(), COL_STATUS)->data(ROLE_BACKUP).toString();
        restoreAction->setEnabled(rowStatus(rows.first()) == StatusDone
                                  && !backup.isEmpty() && QFileInfo::exists(backup));
    }
    else {
        QAction* removeAction = menu.addAction(
            tr("Remove %1 Selected Files" /* "移除选中的 %1 个文件" */).arg(selectedCount));
        connect(removeAction, &QAction::triggered, this, &Widget::onRemoveSelected);
        menu.addAction(tr("Copy Full Path" /* "复制完整路径" */), this, &Widget::onCopyFilePath);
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

        // 没有选中任何单元格时作用于全部行（表头菜单入口）
        QVector<int> targets = selectedSourceRows();
        if (targets.isEmpty()) {
            const int total = ui_fileModel->rowCount();
            for (int row = 0; row < total; ++row) {
                targets.append(row);
            }
        }

        for (int row : targets) {
            QStandardItem* item = ui_fileModel->item(row, COL_ENCODE);
            if (item) {
                item->setText(selectedEncoding);
            }
            QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
            if (statusItem) {
                statusItem->setData(false, ROLE_UNREADABLE);
            }
            QStandardItem* outItem = ui_fileModel->item(row, COL_OUT_ENCODE);
            const QString out = outItem ? outItem->text() : QString();
            setRowStatus(row, selectedEncoding == out ? StatusSkipped : StatusPending);
        }
        refreshFilterView();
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

        QVector<int> targets = selectedSourceRows();
        if (targets.isEmpty()) {
            const int total = ui_fileModel->rowCount();
            for (int row = 0; row < total; ++row) {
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
        refreshFilterView();
        updateActionStates();
    }
}

void Widget::onOpenFileLocation()
{
    const int row = currentSourceRow();
    if (row < 0) {
        return;
    }
    QStandardItem* fullPathItem = ui_fileModel->item(row, COL_FULLPATH);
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
    const int row = currentSourceRow();
    if (row < 0) {
        return;
    }
    QStandardItem* fullPathItem = ui_fileModel->item(row, COL_FULLPATH);
    if (!fullPathItem) {
        return;
    }

    // 使用系统默认程序打开（跨平台）
    QDesktopServices::openUrl(QUrl::fromLocalFile(fullPathItem->text()));
}

void Widget::onCopyFilePath()
{
    QVector<int> rows = selectedSourceRows();
    if (rows.isEmpty()) {
        const int row = currentSourceRow();
        if (row >= 0) {
            rows.append(row);
        }
    }

    QStringList paths;
    for (int row : rows) {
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
    const QVector<int> rows = selectedSourceRows();
    if (rows.isEmpty()) {
        return;
    }
    removeSourceRows(rows);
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

    // 取消：清空所有累积状态
    if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        m_pendingFiles.clear();
        m_pendingDirs.clear();
        m_fromDrop = false;
        if (m_cancelFlag) { m_cancelFlag->storeRelaxed(0); }
        QMessageBox::information(this, tr("Info" /* "提示" */),
                                 tr("File scanning was cancelled." /* "文件扫描已取消。" */));
        updateStatusBar();
        updateActionStates();
        return;
    }

    if (m_fromDrop) {
        // 拖拽：多个目录串行扫描，全部扫完再统一去重并检测
        m_pendingFiles.append(files);
        if (!m_pendingDirs.isEmpty()) {
            startNextPendingDirScan();
            return;
        }
        if (m_pendingFiles.isEmpty()) {
            m_fromDrop = false;
            QMessageBox::information(this, tr("Info" /* "提示" */),
                                     tr("No files found matching the selected types." /* "未找到匹配所选类型的文件。" */));
            updateStatusBar();
            updateActionStates();
            return;
        }
        resetProgressDialog();
        flushPendingPaths();
        return;
    }

    // 文件夹按钮流程：扫描完直接进入检测
    if (files.isEmpty()) {
        QMessageBox::information(this, tr("Info" /* "提示" */),
                                 tr("No files found matching the selected types." /* "未找到匹配所选类型的文件。" */));
        updateStatusBar();
        updateActionStates();
        return;
    }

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
        updateStatusBar();
        updateActionStates();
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

    m_pendingFiles.clear();
    m_pendingDirs.clear();
    m_fromDrop = false;
    updateStatusBar();
    updateActionStates();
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
    items.back()->setEditable(false);

    items.append(new QStandardItem(formatSize(result.fileSize)));
    items[1]->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    items[1]->setEditable(false);

    items.append(new QStandardItem(unknown ? tr("Unknown" /* "未知" */) : result.encoding));
    items.append(new QStandardItem(outEncode));

    QStandardItem* statusItem = new QStandardItem();
    statusItem->setTextAlignment(Qt::AlignCenter);
    statusItem->setEditable(false);
    items.append(statusItem);

    items.append(new QStandardItem(result.filePath));
    items.back()->setEditable(false);

    ui_fileModel->appendRow(items);
    const int row = ui_fileModel->rowCount() - 1;
    invalidateRowIndex();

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
    items.back()->setEditable(false);
    items.append(new QStandardItem("-"));
    items[1]->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    items[1]->setEditable(false);
    items.append(new QStandardItem(tr("Unreadable" /* "无法读取" */)));
    items.append(new QStandardItem(outEncode));

    QStandardItem* statusItem = new QStandardItem();
    statusItem->setTextAlignment(Qt::AlignCenter);
    statusItem->setEditable(false);
    statusItem->setData(true, ROLE_UNREADABLE);
    items.append(statusItem);
    items.append(new QStandardItem(filePath));
    items.back()->setEditable(false);

    ui_fileModel->appendRow(items);
    const int row = ui_fileModel->rowCount() - 1;
    invalidateRowIndex();
    setRowStatus(row, StatusFailed);
    recordFailure(filePath, error);

    m_processedFiles++;
}

void Widget::onDetectTaskFinished()
{
    // 用任务结束计数收尾：取消时 worker 不发结果，单看 processedFiles 永远到不了总数
    m_finishedTaskCount++;

    if (m_finishedTaskCount < m_totalFilesToProcess) {
        return;
    }

    hideProgressDialog();
    if (m_cancelFlag) { m_cancelFlag->storeRelaxed(0); }
    setUiBusy(false);
    ui_fileTable->setSortingEnabled(true);
    refreshFilterView();
    updateActionStates();

    if (m_processedFiles < m_totalFilesToProcess) {
        ui_statusBar->setToolTip(
            tr("%1 file(s) were not detected because the operation was cancelled." /* "有 %1 个文件因操作被取消而未检测。" */)
                .arg(m_totalFilesToProcess - m_processedFiles));
    }
    else {
        ui_statusBar->setToolTip(QString());
    }
}

// ==================== 文件转换相关的槽 ====================

void Widget::onFileConvertProgress(int successCount, int failCount, const QString& currentFile)
{
    m_conversionSuccessCount += successCount;
    m_conversionFailCount += failCount;

    // 按路径直接定位行；原来每个文件都线性扫全表，上千文件时是 O(n²)
    const int row = rowForPath(currentFile);
    if (row >= 0) {
        if (successCount > 0) {
            setRowStatus(row, StatusDone);
        }
        else if (failCount > 0) {
            setRowStatus(row, StatusFailed);
        }
    }

    if (m_progressDialog) {
        const int done = m_conversionSuccessCount + m_conversionFailCount;
        updateProgressDialog(done,
                             m_totalFilesToProcess,
                             tr("Converting: %1" /* "正在转换：%1" */).arg(QFileInfo(currentFile).fileName()));
        updateProgressEta(done, m_totalFilesToProcess);
    }
}

void Widget::onConvertTaskFinished()
{
    m_finishedTaskCount++;

    if (m_finishedTaskCount < m_totalFilesToProcess) {
        return;
    }

    hideProgressDialog();
    setUiBusy(false);
    refreshFilterView();
    updateActionStates();

    const int cancelled = m_totalFilesToProcess - (m_conversionSuccessCount + m_conversionFailCount);

    QString message = tr("Conversion completed:" /* "转换完成：" */) + "\n";
    message += tr("Success: %1 file(s)" /* "成功：%1 个文件" */).arg(m_conversionSuccessCount) + "\n";
    message += tr("Failed: %1 file(s)" /* "失败：%1 个文件" */).arg(m_conversionFailCount);
    if (cancelled > 0) {
        message += "\n";
        message += tr("Cancelled: %1 file(s)" /* "已取消：%1 个文件" */).arg(cancelled);
    }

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

    if (m_cancelFlag) { m_cancelFlag->storeRelaxed(0); }
    refreshFilterView();
    updateActionStates();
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

void Widget::onFileConverted(const QString& filePath, const QString& backupPath)
{
    // 记下本次实际写入的备份路径，撤销时直接用它，不必再猜 .bak 序号
    const int row = rowForPath(filePath);
    if (row < 0) {
        return;
    }
    QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
    if (statusItem) {
        statusItem->setData(backupPath, ROLE_BACKUP);
    }
}

// ==================== 预览 / 撤销 / 报告 ====================

QString Widget::statusText(int status) const
{
    switch (status) {
    case StatusSkipped: return tr("No change" /* "无需转换" */);
    case StatusDone:    return tr("Converted" /* "已转换" */);
    case StatusFailed:  return tr("Failed" /* "失败" */);
    case StatusUnknown: return tr("Needs encoding" /* "待指定编码" */);
    case StatusPending:
    default:            return tr("Ready" /* "待转换" */);
    }
}

void Widget::onPreviewSelected()
{
    const QVector<int> rows = selectedSourceRows();
    if (rows.isEmpty()) {
        return;
    }

    // 多选时逐个查看太慢：这里只预览当前行，但提示还有多少个
    const int row = currentSourceRow() >= 0 && rows.contains(currentSourceRow())
                        ? currentSourceRow()
                        : rows.first();

    QStandardItem* pathItem = ui_fileModel->item(row, COL_FULLPATH);
    QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
    QStandardItem* toItem   = ui_fileModel->item(row, COL_OUT_ENCODE);
    if (!pathItem || !fromItem || !toItem) {
        return;
    }

    if (rowStatus(row) == StatusUnknown) {
        QMessageBox::information(this, tr("Preview" /* "预览" */),
            tr("The source encoding is unknown. Set it before previewing." /* "源编码未知，请先指定源编码。" */));
        return;
    }

    PreviewDialog dialog(pathItem->text(), fromItem->text(), toItem->text(), this);
    dialog.exec();
}

void Widget::onRestoreFromBackup()
{
    const QVector<int> rows = selectedSourceRows();
    if (rows.isEmpty()) {
        return;
    }

    // 先筛出真正能还原的行，避免"部分成功"造成误解
    QVector<int> restorable;
    for (int row : rows) {
        QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
        if (!statusItem || rowStatus(row) != StatusDone) {
            continue;
        }
        const QString backup = statusItem->data(ROLE_BACKUP).toString();
        if (backup.isEmpty() || !QFileInfo::exists(backup)) {
            continue;
        }
        restorable.append(row);
    }

    if (restorable.isEmpty()) {
        QMessageBox::information(this, tr("Undo Conversion" /* "撤销转换" */),
            tr("None of the selected files has a usable backup." /* "选中的文件都没有可用的备份。" */));
        return;
    }

    const auto reply = QMessageBox::question(
        this, tr("Undo Conversion" /* "撤销转换" */),
        tr("Restore %1 file(s) from backup?\nThis overwrites the current content and deletes the backup." /* "用备份还原 %1 个文件？\n这会覆盖当前内容并删除该备份。" */)
            .arg(restorable.size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (reply != QMessageBox::Yes) {
        return;
    }

    setUiBusy(true);

    // 还原要整份读备份再整份写回，几十个大文件放主线程就是几秒无响应，
    // 这里和转换一样丢给 QThreadPool，进度与结果通过信号回填。
    m_restoreFlag = QSharedPointer<QAtomicInt>::create(0);
    m_restoreSuccess = 0;
    m_restoreFailedCount = 0;
    m_restoreFailures.clear();

    QVector<int> restoreRows;
    QStringList  restorePaths;
    restoreRows.reserve(restorable.size());
    restorePaths.reserve(restorable.size());
    for (int row : restorable) {
        QStandardItem* pathItem = ui_fileModel->item(row, COL_FULLPATH);
        if (!pathItem) {
            continue;
        }
        restoreRows.append(row);
        restorePaths.append(pathItem->text());
    }

    if (restorePaths.isEmpty()) {
        setUiBusy(false);
        return;
    }

    m_jobTimer.start();
    m_lastEtaUpdateMs = 0;

    resetProgressDialog();
    showProgressDialog(tr("Undo Conversion" /* "撤销转换" */));
    if (m_progressDialog) {
        m_progressDialog->setRange(0, restorePaths.size());
        m_progressDialog->setValue(0);
        m_progressDialog->setStatus(tr("Restoring from backup..." /* "正在从备份还原..." */));
    }

    RestoreWorker* worker = new RestoreWorker(restoreRows, restorePaths, m_restoreFlag);
    connect(worker, &RestoreWorker::progress, this, &Widget::onRestoreProgress);
    connect(worker, &RestoreWorker::restored, this, &Widget::onRestoreOneDone);
    connect(worker, &RestoreWorker::restoreFailed, this, &Widget::onRestoreOneFailed);
    connect(worker, &RestoreWorker::finished, this, &Widget::onRestoreFinished);
    m_threadPool->start(worker);
}

void Widget::onRestoreProgress(int done, int total, const QString& currentFile)
{
    if (!m_progressDialog) {
        return;
    }
    m_progressDialog->setValue(done);
    if (!currentFile.isEmpty()) {
        m_progressDialog->setDetail(QFileInfo(currentFile).fileName());
    }
    updateProgressEta(done, total);
}

void Widget::onRestoreOneDone(int row)
{
    ++m_restoreSuccess;
    if (row < 0 || row >= ui_fileModel->rowCount()) {
        return;
    }

    // 还原后文件回到转换前的内容，状态退回"待转换"
    QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
    if (statusItem) {
        statusItem->setData(QString(), ROLE_BACKUP);
    }
    QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
    QStandardItem* toItem   = ui_fileModel->item(row, COL_OUT_ENCODE);
    const bool sameEncoding = fromItem && toItem && fromItem->text() == toItem->text();
    setRowStatus(row, sameEncoding ? StatusSkipped : StatusPending);
}

void Widget::onRestoreOneFailed(int row, const QString& error)
{
    ++m_restoreFailedCount;
    QStandardItem* pathItem = (row >= 0 && row < ui_fileModel->rowCount())
                                  ? ui_fileModel->item(row, COL_FULLPATH)
                                  : nullptr;
    const QString path = pathItem ? pathItem->text() : tr("(unknown file)" /* "（未知文件）" */);
    m_restoreFailures.append(QString("%1  —  %2").arg(path, error));
}

void Widget::onRestoreFinished(int succeeded, int failed, bool cancelled)
{
    Q_UNUSED(succeeded)
    Q_UNUSED(failed)

    hideProgressDialog();
    setUiBusy(false);
    refreshFilterView();
    updateActionStates();

    const int total = m_restoreSuccess + m_restoreFailedCount;
    if (cancelled) {
        // 取消时如实说明"还原了几个、还剩几个"，不要让用户以为已经全好了
        QMessageBox::information(this, tr("Undo Conversion" /* "撤销转换" */),
            tr("Undo stopped. %1 of %2 file(s) restored." /* "已停止撤销。%2 个文件中已还原 %1 个。" */)
                .arg(m_restoreSuccess).arg(total));
        return;
    }

    if (m_restoreFailures.isEmpty()) {
        QMessageBox::information(this, tr("Undo Conversion" /* "撤销转换" */),
            tr("Restored %1 file(s) from backup." /* "已从备份还原 %1 个文件。" */).arg(m_restoreSuccess));
    }
    else {
        QMessageBox::warning(this, tr("Undo Conversion" /* "撤销转换" */),
            tr("Restored %1 file(s), %2 failed:" /* "已还原 %1 个，%2 个失败：" */)
                .arg(m_restoreSuccess).arg(m_restoreFailures.size())
            + "\n\n" + m_restoreFailures.join("\n"));
    }
}

QVector<ReportWriter::Row> Widget::collectReportRows() const
{
    QVector<ReportWriter::Row> rows;
    for (int row = 0; row < ui_fileModel->rowCount(); ++row) {
        ReportWriter::Row entry;
        QStandardItem* nameItem = ui_fileModel->item(row, COL_NAME);
        QStandardItem* sizeItem = ui_fileModel->item(row, COL_SIZE);
        QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
        QStandardItem* toItem   = ui_fileModel->item(row, COL_OUT_ENCODE);
        QStandardItem* pathItem = ui_fileModel->item(row, COL_FULLPATH);
        QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);

        entry.fileName = nameItem ? nameItem->text() : QString();
        entry.filePath = pathItem ? pathItem->text() : QString();
        entry.size     = sizeItem ? sizeItem->text() : QString();
        entry.fromEncoding = fromItem ? fromItem->text() : QString();
        entry.toEncoding   = toItem ? toItem->text() : QString();
        entry.status   = statusText(rowStatus(row));

        // 补充信息列：优先放失败原因，其次是备份路径
        if (statusItem) {
            const QString backup = statusItem->data(ROLE_BACKUP).toString();
            if (rowStatus(row) == StatusFailed) {
                for (const auto& failure : m_failures) {
                    if (failure.first == entry.filePath) {
                        entry.detail = failure.second;
                        break;
                    }
                }
            }
            else if (!backup.isEmpty()) {
                entry.detail = tr("Backup: %1" /* "备份：%1" */).arg(backup);
            }
        }

        rows.append(entry);
    }
    return rows;
}

void Widget::startCharacterLossScan(const QList<QPair<int, QString>>& filesToConvert)
{
    m_pendingConvert = filesToConvert;
    m_lossSamples.clear();

    // 预检自己一个取消标志：用户取消预检不应该让随后的转换也被判为已取消
    m_lossScanFlag = QSharedPointer<QAtomicInt>::create(0);

    QVector<CharLossScanner::Item> items;
    items.reserve(filesToConvert.size());
    for (const auto& pair : filesToConvert) {
        QStandardItem* fromItem = ui_fileModel->item(pair.first, COL_ENCODE);
        QStandardItem* toItem   = ui_fileModel->item(pair.first, COL_OUT_ENCODE);
        if (!fromItem || !toItem) {
            continue;
        }
        CharLossScanner::Item item;
        item.filePath     = pair.second;
        item.fromEncoding = fromItem->text();
        item.toEncoding   = toItem->text();
        items.append(item);
    }

    // 文件多时只抽查前若干个：预检是为了"提前发现有问题"，不是精确审计
    const int kSampleFiles = 50;
    CharLossScanner* scanner = new CharLossScanner(items, kSampleFiles, m_lossScanFlag);
    connect(scanner, &CharLossScanner::progress, this, &Widget::onLossScanProgress);
    connect(scanner, &CharLossScanner::fileAffected, this, &Widget::onLossScanFileAffected);
    connect(scanner, &CharLossScanner::scanFinished, this, &Widget::onLossScanFinished);

    showProgressDialog(tr("Checking for Character Loss" /* "正在检查字符丢失" */));
    m_jobTimer.start();
    m_lastEtaUpdateMs = 0;
    if (m_progressDialog) {
        m_progressDialog->setRange(0, qMin(kSampleFiles, items.size()));
        m_progressDialog->setValue(0);
        m_progressDialog->setStatus(tr("Checking files..." /* "正在检查文件..." */));
    }

    m_threadPool->start(scanner);
}

void Widget::onLossScanProgress(int done, int total, const QString& currentFile)
{
    if (!m_progressDialog) {
        return;
    }
    updateProgressDialog(done, total,
                         tr("Checking: %1" /* "正在检查：%1" */).arg(QFileInfo(currentFile).fileName()));
    updateProgressEta(done, total);
}

void Widget::onLossScanFileAffected(const QString& filePath, int lostCount)
{
    if (m_lossSamples.size() < 10) {
        m_lossSamples.append(qMakePair(QFileInfo(filePath).fileName(), lostCount));
    }
}

void Widget::onLossScanFinished(int checked, int affected, int totalLost, int skipped, bool cancelled)
{
    hideProgressDialog();

    if (cancelled) {
        // 取消后必须解除忙碌态，否则按钮永久灰掉、表格也一直不可编辑
        m_pendingConvert.clear();
        setUiBusy(false);
        return;
    }

    if (affected == 0) {
        // 没发现问题就直接进入转换，不打扰用户。
        // 走 beginConversion 而不是先 setUiBusy(false)：后者会让界面闪一下空闲态。
        const QList<QPair<int, QString>> pending = m_pendingConvert;
        m_pendingConvert.clear();
        beginConversion(pending);
        return;
    }

    QStringList samples;
    for (const auto& sample : m_lossSamples) {
        samples.append(tr("%1: %2 character(s)" /* "%1：%2 个字符" */)
                           .arg(sample.first)
                           .arg(sample.second));
    }

    QString message =
        tr("%1 of %2 checked file(s) contain %3 character(s) that cannot be represented in the target encoding.\nThey will be written as '?' and cannot be undone unless you keep a backup." /* "抽查的 %2 个文件中有 %1 个含有目标编码无法表示的字符（共 %3 个）。\n这些字符会被写成 '?'，若不保留备份将无法恢复。" */)
            .arg(affected)
            .arg(checked)
            .arg(totalLost);
    message += "\n\n" + samples.join("\n");
    if (skipped > 0) {
        message += "\n" + tr("(%1 file(s) were not checked.)" /* "（另有 %1 个文件未检查。）" */).arg(skipped);
    }
    if (!ui_backup->isChecked()) {
        message += "\n\n" + tr("Backup is currently disabled." /* "当前未启用备份。" */);
    }
    message += "\n\n" + tr("Continue anyway?" /* "仍要继续吗？" */);

    const auto reply = QMessageBox::warning(
        this, tr("Possible Character Loss" /* "可能存在字符丢失" */),
        message,
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (reply == QMessageBox::Yes) {
        const QList<QPair<int, QString>> pending = m_pendingConvert;
        m_pendingConvert.clear();
        beginConversion(pending);
    }
    else {
        m_pendingConvert.clear();
        setUiBusy(false);
    }
}

void Widget::onExportReport()
{
    if (ui_fileModel->rowCount() == 0) {
        return;
    }

    const QString startDir = m_lastDir.isEmpty() ? QDir::homePath() : m_lastDir;
    const QString suggested = ReportWriter::suggestedFileName(startDir, QStringLiteral("conversion-report"));

    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Report" /* "导出报告" */), suggested,
        tr("CSV Files (*.csv)" /* "CSV 文件 (*.csv)" */));
    if (path.isEmpty()) {
        return;
    }

    QString error;
    if (!ReportWriter::write(path, collectReportRows(), &error)) {
        QMessageBox::critical(this, tr("Export Report" /* "导出报告" */),
            tr("Cannot write the report:\n%1" /* "无法写入报告：\n%1" */).arg(error));
        return;
    }

    m_lastDir = QFileInfo(path).absolutePath();

    QMessageBox box(this);
    box.setWindowTitle(tr("Export Report" /* "导出报告" */));
    box.setIcon(QMessageBox::Information);
    box.setText(tr("Report saved to:\n%1" /* "报告已保存到：\n%1" */).arg(path));
    QPushButton* openBtn = box.addButton(tr("Open Location" /* "打开所在位置" */), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Ok);
    box.exec();

    if (box.clickedButton() == openBtn) {
#ifdef Q_OS_WIN
        QProcess::startDetached("explorer.exe",
                                QStringList() << "/select," << QDir::toNativeSeparators(path));
#else
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
    }
}

// ==================== 进度对话框相关方法 ====================

void Widget::onProgressDialogCanceled()
{
    // 各阶段各有独立标志：取消当前阶段不应把别的阶段也判成已取消
    if (m_lossScanFlag) { m_lossScanFlag->storeRelaxed(1); }
    if (m_restoreFlag) { m_restoreFlag->storeRelaxed(1); }
    if (m_cancelFlag) { m_cancelFlag->storeRelaxed(1); }
}

void Widget::showProgressDialog(const QString& title)
{
    if (!m_progressDialog) {
        m_progressDialog = new ProgressDialog(this);
        connect(m_progressDialog, &ProgressDialog::canceled, this, &Widget::onProgressDialogCanceled);
    }

    m_progressDialog->reset();
    m_progressDialog->setTitle(title);
    m_progressDialog->show();
    // 这里**不能**调用 processEvents()。
    // 它会把"预检/转换已完成"这类排队信号当场派发，于是后续的告警框、
    // 甚至整批转换都会嵌套在"启动任务"这次调用里执行 ——
    // 表现为点一下"开始转换"要卡好几秒才返回，且流程可重入。
    // 拉起任务全是异步的，事件循环很快就会跑到这一帧，对话框自然会画出来。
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
        m_progressDialog->setStatus(status);
    }
}

QString Widget::formatDuration(qint64 milliseconds) const
{
    if (milliseconds < 0) {
        return QString();
    }
    const qint64 totalSeconds = milliseconds / 1000;
    if (totalSeconds < 60) {
        return tr("%1s" /* "%1 秒" */).arg(totalSeconds);
    }
    const qint64 minutes = totalSeconds / 60;
    const qint64 seconds = totalSeconds % 60;
    return tr("%1m %2s" /* "%1 分 %2 秒" */).arg(minutes).arg(seconds);
}

void Widget::updateProgressEta(int value, int maximum)
{
    if (!m_progressDialog || value <= 0 || maximum <= 0 || value >= maximum) {
        return;
    }
    if (!m_jobTimer.isValid()) {
        return;
    }

    // 限流：一个大目录上千文件时，每完成一个文件就改一次标签会导致界面抖动
    const qint64 elapsed = m_jobTimer.elapsed();
    if (elapsed - m_lastEtaUpdateMs < 400) {
        return;
    }
    m_lastEtaUpdateMs = elapsed;

    const qint64 remaining = elapsed * (maximum - value) / value;
    // 单独一行显示耗时，不覆盖主状态文本
    m_progressDialog->setDetail(
        tr("Elapsed %1 · about %2 left" /* "已用 %1 · 剩余约 %2" */)
            .arg(formatDuration(elapsed), formatDuration(remaining)));
}

void Widget::resetProgressDialog()
{
    m_processedFiles = 0;
    m_conversionSuccessCount = 0;
    m_conversionFailCount = 0;
    m_finishedTaskCount = 0;
    m_failures.clear();
}

void Widget::updateStatusBar()
{
    const int total = ui_fileModel ? ui_fileModel->rowCount() : 0;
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

    const int visible = ui_proxyModel ? ui_proxyModel->rowCount() : total;
    const int selectedRows = selectedSourceRows().size();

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
    if (visible != total) {
        text += "   ·   " + tr("Shown: %1" /* "显示 %1" */).arg(visible);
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
    const QVector<int> selected = selectedSourceRows();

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
    if (ui_backup) {
        ui_backup->setEnabled(!m_busy);
    }
    if (ui_export) {
        ui_export->setEnabled(hasFiles && !m_busy);
    }

    // 预览/撤销只针对选中行：没选中就没有明确目标
    const bool hasSelection = !selected.isEmpty();
    if (ui_preview) {
        ui_preview->setEnabled(hasSelection && !m_busy);
    }
    if (ui_restore) {
        // 只对"已转换且有备份"的行有意义，否则按钮点了也没反应
        bool restorable = false;
        for (int row : selected) {
            QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
            const QString backup = statusItem ? statusItem->data(ROLE_BACKUP).toString() : QString();
            if (rowStatus(row) == StatusDone && !backup.isEmpty() && QFileInfo::exists(backup)) {
                restorable = true;
                break;
            }
        }
        ui_restore->setEnabled(restorable && !m_busy);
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

void Widget::beginNewJob()
{
    // 上一批 worker 可能还在退出过程中：先把旧标志置为已取消，再换用全新的标志。
    // 共享指针保证旧 worker 手里的标志不会悬垂，新一轮也不会把旧 worker 重新"复活"。
    if (m_cancelFlag) {
        m_cancelFlag->storeRelaxed(1);
    }
    m_cancelFlag = QSharedPointer<QAtomicInt>::create(0);
}

void Widget::startFileScanning(const QString& dirPath, const QStringList& extensions)
{
    // 串行扫描多个目录时不能重置进度状态，否则计数会互相覆盖
    if (m_pendingDirs.isEmpty()) {
        resetProgressDialog();
        beginNewJob();
    }
    showProgressDialog(tr("Scanning Files" /* "正在扫描文件" */));
    setUiBusy(true);

    FileScanWorker* worker = new FileScanWorker(dirPath, extensions, m_cancelFlag);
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
    beginNewJob();
    m_totalFilesToProcess = files.size();
    m_processedFiles = 0;

    // 检测期间关闭排序，避免逐行插入触发重排
    ui_fileTable->setSortingEnabled(false);

    showProgressDialog(tr("Detecting Encodings" /* "正在检测编码" */));
    setUiBusy(true);

    if (m_progressDialog) {
        m_progressDialog->setRange(0, m_totalFilesToProcess);
        m_progressDialog->setValue(0);
        m_progressDialog->setStatus(tr("Starting detection..." /* "开始检测..." */));
        // 同 showProgressDialog：这里也不能 processEvents，
        // 否则第一个 worker 的结果会在循环启动前就被派发处理
    }

    // 启动多个EncodingDetectWorker并行处理
    for (const QString& filePath : files) {
        EncodingDetectWorker* worker = new EncodingDetectWorker(filePath, m_cancelFlag);
        connect(worker, &EncodingDetectWorker::resultReady, this, &Widget::onEncodingDetected);
        connect(worker, &EncodingDetectWorker::errorOccurred, this, &Widget::onEncodingDetectError);
        connect(worker, &EncodingDetectWorker::taskFinished, this, &Widget::onDetectTaskFinished);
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
        QStandardItem* fromItem = ui_fileModel->item(row, COL_ENCODE);
        QStandardItem* toItem   = ui_fileModel->item(row, COL_OUT_ENCODE);
        QStandardItem* pathItem = ui_fileModel->item(row, COL_FULLPATH);
        if (!fromItem || !toItem || !pathItem) {
            continue;
        }

        const QString fromEncoding = fromItem->text();
        const QString toEncoding   = toItem->text();
        const QString filePath     = pathItem->text();

        // 读不出来的文件再试也没意义，跳过但保留在列表里
        QStandardItem* statusItem = ui_fileModel->item(row, COL_STATUS);
        if (statusItem && statusItem->data(ROLE_UNREADABLE).toBool()) {
            continue;
        }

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
        refreshFilterView();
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

    // 转换前先评估字符丢失风险：目标编码不支持某些字符时会静默写成 '?'，
    // 这类损坏事后很难发现，所以在动手前明确告警一次。
    // 预检要读文件，放到后台线程做，否则点"开始转换"后界面会先僵住几秒。
    setUiBusy(true);
    startCharacterLossScan(filesToConvert);
}

void Widget::beginConversion(const QList<QPair<int, QString>>& filesToConvert)
{
    if (filesToConvert.isEmpty()) {
        setUiBusy(false);
        return;
    }

    // 备份与否由工具栏上的常驻勾选框决定，不再每次弹窗询问
    const bool needBackup = ui_backup->isChecked();

    // 重置进度并开始转换
    resetProgressDialog();
    beginNewJob();
    m_totalFilesToProcess = filesToConvert.size();
    m_conversionSuccessCount = 0;
    m_conversionFailCount = 0;

    showProgressDialog(tr("Converting Files" /* "正在转换文件" */));
    setUiBusy(true);

    m_jobTimer.start();
    m_lastEtaUpdateMs = 0;

    if (m_progressDialog) {
        m_progressDialog->setRange(0, m_totalFilesToProcess);
        m_progressDialog->setValue(0);
        m_progressDialog->setStatus(tr("Starting conversion..." /* "开始转换..." */));
    }

    // 启动多个FileConvertWorker并行处理
    for (const auto& filePair : filesToConvert) {
        int row = filePair.first;
        QString filePath = filePair.second;
        QString fromEncoding = ui_fileModel->item(row, COL_ENCODE)->text();
        QString toEncoding = ui_fileModel->item(row, COL_OUT_ENCODE)->text();

        FileConvertWorker* worker = new FileConvertWorker(filePath, fromEncoding, toEncoding, needBackup, m_cancelFlag);
        connect(worker, &FileConvertWorker::progressUpdated, this, &Widget::onFileConvertProgress);
        connect(worker, &FileConvertWorker::conversionError, this, &Widget::onFileConvertError);
        connect(worker, &FileConvertWorker::fileConverted, this, &Widget::onFileConverted);
        connect(worker, &FileConvertWorker::taskFinished, this, &Widget::onConvertTaskFinished);
        m_threadPool->start(worker);
    }
}