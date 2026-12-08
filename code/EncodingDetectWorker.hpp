#ifndef ENCODINGDETECTWORKER_HPP
#define ENCODINGDETECTWORKER_HPP

#include <QObject>
#include <QString>
#include <QRunnable>
#include <QAtomicInt>
#include <QSharedPointer>

struct FileEncodingResult {
    QString filePath;
    QString encoding;
    qint64  fileSize;
};
Q_DECLARE_METATYPE(FileEncodingResult)



class EncodingDetectWorker : public QObject, public QRunnable
{
    Q_OBJECT

public:
    EncodingDetectWorker(const QString& filePath, QSharedPointer<QAtomicInt> cancelFlag = nullptr);
    ~EncodingDetectWorker();

    void run() override;

signals:
    void resultReady(const FileEncodingResult& result);
    void errorOccurred(const QString& filePath, const QString& error);

    // 无论成功、失败还是被取消，run() 结束时都会发一次，
    // 由界面据此推进计数，避免取消后计数永远到不了总数而卡在忙碌态
    void taskFinished();

private:
    QString     m_filePath;
    QSharedPointer<QAtomicInt> m_cancelFlag;
};


#endif   // ENCODINGDETECTWORKER_HPP
