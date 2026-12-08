#ifndef RESTOREWORKER_HPP
#define RESTOREWORKER_HPP

#include <QObject>
#include <QRunnable>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QAtomicInt>
#include <QSharedPointer>

/**
 * 从备份还原文件（撤销转换），在后台线程批量执行。
 *
 * 为什么单独做一个 worker：还原要整份读备份、再整份写回文件，
 * 几十个大文件放主线程就是好几秒的无响应（还没有任何进度提示）。
 * 转换、扫描、检测、预览都已经在 QThreadPool 里，撤销是最后一条
 * 还在主线程做批量 I/O 的路径，这里补齐。
 */
class RestoreWorker : public QObject, public QRunnable
{
    Q_OBJECT

public:
    /**
     * rows 与 paths 一一对应：rows 是界面行号，用于回填状态；
     * paths 是原始文件路径，备份位置由 BackupUtil 自行查找。
     */
    RestoreWorker(const QVector<int>& rows,
                  const QStringList& paths,
                  QSharedPointer<QAtomicInt> cancelFlag);
    ~RestoreWorker() override;

    void run() override;

signals:
    void progress(int done, int total, const QString& currentFile);

    // 单个文件还原成功；row 供界面把该行状态改回"待转换"
    void restored(int row);

    // 单个文件还原失败
    void restoreFailed(int row, const QString& error);

    // 无论完成、失败还是取消都发一次，供界面收尾
    void finished(int succeeded, int failed, bool cancelled);

private:
    QVector<int>  m_rows;
    QStringList   m_paths;
    QSharedPointer<QAtomicInt> m_cancelFlag;
};

#endif   // RESTOREWORKER_HPP