#ifndef PREVIEWWORKER_HPP
#define PREVIEWWORKER_HPP

#include <QObject>
#include <QRunnable>
#include <QString>
#include <QStringList>
#include <QAtomicInt>
#include <QSharedPointer>

/**
 * 预览内容的后台计算。
 *
 * 预览要读文件、解码、再按目标编码编码回解码、统计无法映射的字符。
 * 逐字符探测那些字符的过程在大文件上要几百毫秒，
 * 放在主线程会让对话框"点了没反应"，所以整体挪到线程池。
 */
class PreviewWorker : public QObject, public QRunnable
{
    Q_OBJECT

public:
    struct Result {
        QString     sourceText;   // 按源编码解码后的内容
        QString     targetText;   // 按目标编码写回再读回的内容
        QStringList samples;      // 无法映射的字符样例
        int         lostCount = 0;
        qint64      fileSize = 0;
        bool        truncated = false;   // 只读取了文件开头一段
        QString     error;               // 非空表示失败
    };

    PreviewWorker(const QString& filePath,
                  const QString& fromEncoding,
                  const QString& toEncoding,
                  QSharedPointer<QAtomicInt> cancelFlag);
    ~PreviewWorker() override;

    void run() override;

signals:
    void finished(const PreviewWorker::Result& result);

private:
    QString m_filePath;
    QString m_fromEncoding;
    QString m_toEncoding;
    QSharedPointer<QAtomicInt> m_cancelFlag;
};

Q_DECLARE_METATYPE(PreviewWorker::Result)

#endif   // PREVIEWWORKER_HPP