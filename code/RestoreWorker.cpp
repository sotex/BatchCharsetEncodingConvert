#include "RestoreWorker.hpp"

#include "BackupUtil.hpp"

RestoreWorker::RestoreWorker(const QVector<int>& rows,
                             const QStringList& paths,
                             QSharedPointer<QAtomicInt> cancelFlag)
    : m_rows(rows)
    , m_paths(paths)
    , m_cancelFlag(cancelFlag)
{
    // 与其它 worker 一致：由线程池负责释放，否则每个任务都漏一个对象
    setAutoDelete(true);
}

RestoreWorker::~RestoreWorker() = default;

void RestoreWorker::run()
{
    const int total = m_paths.size();
    int succeeded = 0;
    int failed = 0;

    for (int i = 0; i < total; ++i) {
        // 取消后立刻收手：每个文件都要整份读写，继续做下去用户等得更久
        if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
            emit finished(succeeded, failed, true);
            return;
        }

        const int row = (i < m_rows.size()) ? m_rows.at(i) : -1;
        const QString path = m_paths.at(i);

        emit progress(i, total, path);

        QString usedBackup;
        QString error;
        if (BackupUtil::restore(path, &usedBackup, &error)) {
            ++succeeded;
            emit restored(row);
        }
        else {
            ++failed;
            emit restoreFailed(row, error);
        }
    }

    emit progress(total, total, QString());
    emit finished(succeeded, failed, false);
}