#include "EncodingDetectWorker.hpp"
#include "CharsetDetector.hpp"

#include <QFile>
#include <QDebug>

EncodingDetectWorker::EncodingDetectWorker(const QString& filePath, QSharedPointer<QAtomicInt> cancelFlag)
    : m_filePath(filePath)
    , m_cancelFlag(cancelFlag)
{
    setAutoDelete(true);
}

EncodingDetectWorker::~EncodingDetectWorker()
{
}

void EncodingDetectWorker::run()
{
    // 已取消则直接返回，不再读文件
    if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        emit taskFinished();
        return;
    }

    QFile file(m_filePath);

    if (!file.open(QFile::ReadOnly)) {
        emit errorOccurred(m_filePath, QString("Cannot open file: %1").arg(file.errorString()));
        emit taskFinished();
        return;
    }

    qint64     filesize = file.size();
    QString    encoding;
    CharsetDetector det;

    try {
        encoding = det.detectFile(file);
    }
    catch (const std::exception& e) {
        emit errorOccurred(m_filePath, QString("Detection failed: %1").arg(e.what()));
        emit taskFinished();
        return;
    }

    // 检测耗时可能较长，结束后再检查一次是否被取消
    if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        emit taskFinished();
        return;
    }

    FileEncodingResult result;
    result.filePath = m_filePath;
    result.encoding = encoding;
    result.fileSize = filesize;

    emit resultReady(result);
    emit taskFinished();
}