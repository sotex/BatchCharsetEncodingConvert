#ifndef CHARLOSSCANNER_HPP
#define CHARLOSSCANNER_HPP

#include <QObject>
#include <QRunnable>
#include <QString>
#include <QVector>
#include <QAtomicInt>
#include <QSharedPointer>

/**
 * 转换前的一致性预检：扫一遍待转换文件，找出目标编码无法表示的字符。
 *
 * 必须放在后台线程：预检要逐个读文件，几十个文件在主线程读会让
 * "点击开始转换 → 弹出告警" 之间出现明显冻结，看起来像无响应。
 */
class CharLossScanner : public QObject, public QRunnable
{
    Q_OBJECT

public:
    struct Item {
        QString filePath;      // 完整路径
        QString fromEncoding;  // 源编码名
        QString toEncoding;    // 目标编码名
    };

    CharLossScanner(const QVector<Item>& items,
                    int maxFiles,
                    QSharedPointer<QAtomicInt> cancelFlag);
    ~CharLossScanner() override;

    void run() override;

signals:
    void progress(int done, int total, const QString& currentFile);

    // 某个文件存在无法映射的字符（lostCount > 0）
    void fileAffected(const QString& filePath, int lostCount);

    // 无论完成、失败还是取消都会发一次，供界面收尾
    void scanFinished(int checked, int affected, int totalLost, int skipped, bool cancelled);

private:
    QVector<Item> m_items;
    int           m_maxFiles;
    QSharedPointer<QAtomicInt> m_cancelFlag;
};

#endif   // CHARLOSSCANNER_HPP