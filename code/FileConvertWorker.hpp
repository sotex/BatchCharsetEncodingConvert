#ifndef FILECONVERTWORKER_HPP
#define FILECONVERTWORKER_HPP

#include <QObject>
#include <QString>
#include <QRunnable>
#include <QAtomicInt>
#include <QSharedPointer>

class QTextCodec;

class FileConvertWorker : public QObject, public QRunnable
{
    Q_OBJECT

public:
    FileConvertWorker(const QString& filePath,
                      const QString& fromEncoding,
                      const QString& toEncoding,
                      bool createBackup,
                      QSharedPointer<QAtomicInt> cancelFlag);
    ~FileConvertWorker();

    void run() override;

signals:
    void progressUpdated(int successCount, int failCount, const QString& currentFile);
    void conversionCompleted(int successCount, int failCount);
    void conversionError(const QString& filePath, const QString& error);

    // 成功转换后回报实际使用的备份文件（未备份时为空），供界面做"撤销/恢复"
    void fileConverted(const QString& filePath, const QString& backupPath);

    // 无进度可报（被取消）时也会发一次，保证界面计数能收尾
    void taskFinished();

private:
    static QString backupPathFor(const QString& filePath);
    bool backupFile(const QString& filePath, QString* backupPath, QString* error);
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
    QSharedPointer<QAtomicInt> m_cancelFlag;
};

#endif   // FILECONVERTWORKER_HPP