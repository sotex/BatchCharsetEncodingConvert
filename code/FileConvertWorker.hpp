#ifndef FILECONVERTWORKER_HPP
#define FILECONVERTWORKER_HPP

#include <QObject>
#include <QString>
#include <QRunnable>
#include <QAtomicInt>

class QTextCodec;

class FileConvertWorker : public QObject, public QRunnable
{
    Q_OBJECT

public:
    FileConvertWorker(const QString& filePath,
                      const QString& fromEncoding,
                      const QString& toEncoding,
                      bool createBackup,
                      QAtomicInt* cancelFlag);
    ~FileConvertWorker();

    void run() override;

signals:
    void progressUpdated(int successCount, int failCount, const QString& currentFile);
    void conversionCompleted(int successCount, int failCount);
    void conversionError(const QString& filePath, const QString& error);

private:
    static QString backupPathFor(const QString& filePath);
    bool backupFile(const QString& filePath, QString* error);
    bool convertFile(const QString& filePath,
                     QTextCodec* fromCodec,
                     QTextCodec* toCodec,
                     bool writeBom,
                     QString* error);

private:
    QString        m_filePath;
    QString        m_fromEncoding;
    QString        m_toEncoding;
    bool           m_createBackup;
    QAtomicInt*    m_cancelFlag;
};

#endif   // FILECONVERTWORKER_HPP