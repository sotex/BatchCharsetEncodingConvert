#ifndef WIDGET_H
#define WIDGET_H

#include "EncodingDetectWorker.hpp"
#include "ReportWriter.hpp"
#include "CharLossScanner.hpp"

#include <QDir>
#include <QWidget>
#include <QThreadPool>
#include <QAtomicInt>
#include "ProgressDialog.hpp"
#include <QVector>
#include <QPair>
#include <QStringList>
#include <QList>
#include <QHash>
#include <QSharedPointer>
#include <QKeySequence>
#include <QElapsedTimer>

class QTableView;
class QStandardItemModel;
class QSortFilterProxyModel;
class QPushButton;
class QComboBox;
class QLabel;
class QMenu;
class QLineEdit;
class QCheckBox;
class QCloseEvent;
class QDragEnterEvent;
class QDropEvent;

class Widget : public QWidget
{
    Q_OBJECT

public:
    // 列索引
    static const int COL_NAME       = 0;  // 文件名
    static const int COL_SIZE       = 1;  // 大小
    static const int COL_ENCODE     = 2;  // 源编码
    static const int COL_OUT_ENCODE = 3;  // 输出编码
    static const int COL_STATUS     = 4;  // 状态
    static const int COL_FULLPATH   = 5;  // 隐藏的完整路径列

    // 状态列上的附加标记：文件读取失败，重试转换没有意义
    static const int ROLE_UNREADABLE = Qt::UserRole + 1;

    // 状态列上的附加标记：本次转换时写入的备份文件路径（用于撤销）
    static const int ROLE_BACKUP = Qt::UserRole + 2;

    // 行状态，存于 COL_STATUS 的 Qt::UserRole
    enum FileStatus {
        StatusPending = 0,   // 待转换
        StatusSkipped,       // 无需转换
        StatusDone,          // 已转换
        StatusFailed,        // 失败
        StatusUnknown        // 编码未知
    };

public:
    Widget(QWidget* parent = 0);
    ~Widget();

public slots:
    void fileSelectSlot();
    void dirSelectSlot();
    void convertToSlot();

protected:
    // 拖拽添加文件 / 文件夹
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

    void closeEvent(QCloseEvent* event) override;

private slots:
    void onHeaderContextMenu(const QPoint& pos);
    void onTableContextMenu(const QPoint& pos);
    void onSetUniformOutEncode();
    void onSetSelectedEncode();
    void onSetSelectedOutEncode();
    void onOpenFileLocation();
    void onOpenWithNotepad();
    void onCopyFilePath();
    void onRemoveSelected();

    void onUniformOutputChanged(int index);
    void onClearList();
    void onSelectionChanged();

    // 第三批：预览 / 还原 / 报告
    void onPreviewSelected();
    void onRestoreFromBackup();
    void onExportReport();
    void onFileConverted(const QString& filePath, const QString& backupPath);

    // 第四批：转换前字符丢失预检（后台线程）
    void onLossScanProgress(int done, int total, const QString& currentFile);
    void onLossScanFileAffected(const QString& filePath, int lostCount);
    void onLossScanFinished(int checked, int affected, int totalLost, int skipped, bool cancelled);

    // 第四批：撤销（从备份还原）在后台线程执行
    void onRestoreProgress(int done, int total, const QString& currentFile);
    void onRestoreOneDone(int row);
    void onRestoreOneFailed(int row, const QString& error);
    void onRestoreFinished(int succeeded, int failed, bool cancelled);

    // 筛选与搜索
    void onFilterChanged();
    void focusSearchField();

    // 文件扫描相关的槽
    void onFileScanProgress(int currentCount, const QString& currentFile);
    void onFileScanCompleted(const QStringList& files);
    void onFileScanError(const QString& error);

    // 编码检测相关的槽
    void onEncodingDetected(const FileEncodingResult& result);
    void onEncodingDetectError(const QString& filePath, const QString& error);
    void onDetectTaskFinished();

    // 文件转换相关的槽
    void onFileConvertProgress(int successCount, int failCount, const QString& currentFile);
    void onFileConvertCompleted(int successCount, int failCount);
    void onFileConvertError(const QString& filePath, const QString& error);
    void onConvertTaskFinished();

    // 进度对话框取消槽
    void onProgressDialogCanceled();

private:
    void addPaths(const QStringList& paths);   // 拖拽入口：文件 + 文件夹混合
    void initFileTable();
    void initToolBar();
    void initFilterBar();
    void initShortcuts();
    QString askUnknownEncoding(int count);

    QString formatSize(qint64 bytes) const;
    QString uniformOutputEncoding() const;
    int     rowStatus(int row) const;
    void    setRowStatus(int row, int status);
    void    applyUniformOutput(const QString& encoding);
    void    recordFailure(const QString& filePath, const QString& reason);
    QString failureReport() const;
    bool    isDuplicatePath(const QString& filePath) const;

    // 视图经代理模型过滤，行号需要映射回源模型
    QVector<int> selectedSourceRows() const;
    int          currentSourceRow() const;
    void         removeSourceRows(QVector<int> rows);

    // 筛选后重算可见行与统计
    void refreshFilterView();

    // 拖拽：多个目录需要串行扫描，再统一检测
    void startNextPendingDirScan();
    void flushPendingPaths();

    // 文件类型目录：dirSelectSlot 的类型对话框与拖拽扫描共用
    static QVector<QPair<QString, QStringList>> fileTypeCatalog();
    static QStringList allSupportedExtensions();

    // 设置持久化
    void loadSettings();
    void saveSettings();

    // 多线程任务方法
    void beginNewJob();
    void startFileScanning(const QString& dirPath, const QStringList& extensions);
    void startEncodingDetection(const QStringList& files);
    void startFileConversion();

    // UI更新方法
    void showProgressDialog(const QString& title);
    void hideProgressDialog();
    void updateProgressDialog(int value, int maximum, const QString& status);
    void resetProgressDialog();
    void updateStatusBar();      // 同时刷新统计与筛选可见性
    void updateActionStates();
    void setUiBusy(bool busy);

    void addShortcut(const QKeySequence& key, void (Widget::*slot)());

    // 第三批：把当前表格内容整理成报告行
    QVector<ReportWriter::Row> collectReportRows() const;
    QString statusText(int status) const;

    // 第四批
    // 转换前在后台线程抽查待转换文件，检测目标编码无法表示的字符
    void startCharacterLossScan(const QList<QPair<int, QString>>& filesToConvert);
    void beginConversion(const QList<QPair<int, QString>>& filesToConvert);

    // 路径 → 源模型行号。转换/还原时按路径回查，避免每次都线性扫全表
    int     rowForPath(const QString& filePath) const;
    void    rebuildRowIndex() const;
    void    invalidateRowIndex();

    // 进度框剩余时间估算
    void    updateProgressEta(int value, int maximum);
    QString formatDuration(qint64 milliseconds) const;

private:
    QTableView*             ui_fileTable;
    QStandardItemModel*     ui_fileModel;
    QSortFilterProxyModel*  ui_proxyModel;
    QPushButton*        ui_fileSelect;
    QPushButton*        ui_dirSelect;
    QPushButton*        ui_clearList;
    QPushButton*        ui_ConvertTo;
    QPushButton*        ui_Exit;
    QComboBox*          ui_uniformOut;
    QCheckBox*          ui_backup;
    QLineEdit*          ui_search;
    QComboBox*          ui_statusFilter;
    QPushButton*        ui_preview;              // 转换预览
    QPushButton*        ui_restore;              // 从备份还原
    QPushButton*        ui_export;               // 导出 CSV 报告
    QLabel*             ui_statusBar;

    QVector<QPair<QString, QString>> m_failures; // 转换失败清单（路径 + 原因）
    bool                m_busy;

    // 持久化状态
    QString             m_lastDir;               // 上次使用的目录
    QStringList         m_lastExtensions;        // 上次文件夹扫描的扩展名集合
    QList<int>          m_lastTypeIndexes;       // 上次勾选的类型序号（用于还原勾选状态）

    // 拖拽累积
    QStringList         m_pendingFiles;
    QStringList         m_pendingDirs;
    bool                m_fromDrop;               // 扫描是否由拖拽发起

    // 多线程相关成员
    QThreadPool*        m_threadPool;
    QSharedPointer<QAtomicInt> m_cancelFlag;      // 当前任务的取消标志（每个任务独立）
    ProgressDialog*     m_progressDialog;
    int                 m_totalFilesToProcess;
    int                 m_processedFiles;
    int                 m_conversionSuccessCount;
    int                 m_conversionFailCount;
    int                 m_finishedTaskCount;      // 已结束的 worker 数（含被取消的）
    int                 m_jobEpoch;              // 任务世代号，用于丢弃上一批迟到的信号

    // 第四批：路径索引（延迟构建，任何行增删都会作废）
    mutable QHash<QString, int> m_rowIndex;
    mutable bool                m_rowIndexValid;

    // 第四批：字符丢失预检结果
    QSharedPointer<QAtomicInt>  m_lossScanFlag;   // 与转换任务分开，取消预检不影响转换
    QList<QPair<QString, int>>  m_lossSamples;    // 文件名 → 丢失字符数
    QList<QPair<int, QString>>  m_pendingConvert;  // 预检通过后待转换的行

    // 第四批：进度与耗时
    QElapsedTimer       m_jobTimer;
    qint64              m_lastEtaUpdateMs;

    // 第四批：撤销任务的收尾状态
    QSharedPointer<QAtomicInt> m_restoreFlag;     // 与转换/预检分开，互不干扰
    int                 m_restoreSuccess;
    int                 m_restoreFailedCount;
    QStringList         m_restoreFailures;
};

#endif   // WIDGET_H