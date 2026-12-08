#ifndef WIDGET_H
#define WIDGET_H

#include "EncodingDetectWorker.hpp"
#include "ReportWriter.hpp"

#include <QDir>
#include <QWidget>
#include <QThreadPool>
#include <QAtomicInt>
#include <QProgressDialog>
#include <QVector>
#include <QPair>
#include <QStringList>
#include <QList>
#include <QSharedPointer>
#include <QKeySequence>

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

    // 转换前扫描待转换行，如有字符无法用目标编码表示则先告警；返回 false 表示用户取消
    bool confirmCharacterLoss(const QList<QPair<int, QString>>& filesToConvert);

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
    QProgressDialog*    m_progressDialog;
    int                 m_totalFilesToProcess;
    int                 m_processedFiles;
    int                 m_conversionSuccessCount;
    int                 m_conversionFailCount;
    int                 m_finishedTaskCount;      // 已结束的 worker 数（含被取消的）
    int                 m_jobEpoch;              // 任务世代号，用于丢弃上一批迟到的信号
};

#endif   // WIDGET_H