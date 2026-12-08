#ifndef ENCODINGDETECTWORKER_HPP
#define ENCODINGDETECTWORKER_HPP

#include <QObject>
#include <QString>
#include <QRunnable>
#include <QAtomicInt>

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
    EncodingDetectWorker(const QString& filePath, QAtomicInt* cancelFlag = nullptr);
    ~EncodingDetectWorker();

    void run() override;

signals:
    void resultReady(const FileEncodingResult& result);
    void errorOccurred(const QString& filePath, const QString& error);

private:
    QString     m_filePath;
    QAtomicInt* m_cancelFlag;
};


#endif   // ENCODINGDETECTWORKER_HPP
