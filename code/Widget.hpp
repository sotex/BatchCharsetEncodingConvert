#ifndef WIDGET_H
#define WIDGET_H

#include "EncodingDetectWorker.hpp"

#include <QDir>
#include <QWidget>
#include <QThreadPool>
#include <QAtomicInt>
#include <QProgressDialog>
#include <QVector>
#include <QPair>

class QTableView;
class QStandardItemModel;
class QPushButton;
class QComboBox;
class QLabel;
class QMenu;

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

    // 文件扫描相关的槽
    void onFileScanProgress(int currentCount, const QString& currentFile);
    void onFileScanCompleted(const QStringList& files);
    void onFileScanError(const QString& error);

    // 编码检测相关的槽
    void onEncodingDetected(const FileEncodingResult& result);
    void onEncodingDetectError(const QString& filePath, const QString& error);

    // 文件转换相关的槽
    void onFileConvertProgress(int successCount, int failCount, const QString& currentFile);
    void onFileConvertCompleted(int successCount, int failCount);
    void onFileConvertError(const QString& filePath, const QString& error);

    // 进度对话框取消槽
    void onProgressDialogCanceled();

private:
    void addToFileModel(QStringList filenames);
    void initFileTable();
    void initToolBar();
    void scanFilesRecursively(QDir dir, const QStringList& extensions, QStringList& fileList);
    QString askUnknownEncoding(int count);

    QString formatSize(qint64 bytes) const;
    QString uniformOutputEncoding() const;
    int     rowStatus(int row) const;
    void    setRowStatus(int row, int status);
    void    applyUniformOutput(const QString& encoding);
    void    recordFailure(const QString& filePath, const QString& reason);
    QString failureReport() const;
    bool    isDuplicatePath(const QString& filePath) const;

    // 多线程任务方法
    void startFileScanning(const QString& dirPath, const QStringList& extensions);
    void startEncodingDetection(const QStringList& files);
    void startFileConversion();

    // UI更新方法
    void showProgressDialog(const QString& title);
    void hideProgressDialog();
    void updateProgressDialog(int value, int maximum, const QString& status);
    void resetProgressDialog();
    void updateStatusBar();
    void updateActionStates();
    void setUiBusy(bool busy);

private:
    QTableView*         ui_fileTable;
    QStandardItemModel* ui_fileModel;
    QPushButton*        ui_fileSelect;
    QPushButton*        ui_dirSelect;
    QPushButton*        ui_clearList;
    QPushButton*        ui_ConvertTo;
    QPushButton*        ui_Exit;
    QComboBox*          ui_uniformOut;
    QLabel*             ui_statusBar;
    QMenu*              m_contextMenu;
    QString             m_unknownEncoding;       // 全局未知编码设置
    bool                m_applyToAllUnknown;     // 是否应用到全部未知编码文件

    QVector<QPair<QString, QString>> m_failures; // 转换失败清单（路径 + 原因）
    bool                m_busy;

    // 多线程相关成员
    QThreadPool*        m_threadPool;
    QAtomicInt          m_cancelFlag;
    QProgressDialog*    m_progressDialog;
    int                 m_totalFilesToProcess;
    int                 m_processedFiles;
    int                 m_conversionSuccessCount;
    int                 m_conversionFailCount;
};

#endif   // WIDGET_H