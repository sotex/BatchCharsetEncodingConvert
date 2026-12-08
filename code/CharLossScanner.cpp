#include "CharLossScanner.hpp"
#include "EncodingNames.hpp"

#include <QFile>
#include <QFileInfo>
#include <QTextCodec>

namespace {

// 与 PreviewDialog 保持一致：只看文件开头这一段，够判断字符集兼容性
const int kHeadBytes = 256 * 1024;

// 预检只读这么多字节就够；再大也只是浪费时间
QByteArray readHead(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QFile::ReadOnly)) {
        return QByteArray();
    }
    return file.read(kHeadBytes);
}

} // namespace

CharLossScanner::CharLossScanner(const QVector<Item>& items,
                                 int maxFiles,
                                 QSharedPointer<QAtomicInt> cancelFlag)
    : m_items(items)
    , m_maxFiles(maxFiles)
    , m_cancelFlag(cancelFlag)
{
    setAutoDelete(true);
}

CharLossScanner::~CharLossScanner()
{
}

void CharLossScanner::run()
{
    const int total = qMin(m_maxFiles, m_items.size());
    int checked  = 0;
    int affected = 0;
    int totalLost = 0;

    for (int i = 0; i < total; ++i) {
        if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
            emit scanFinished(checked, affected, totalLost, m_items.size() - checked, true);
            return;
        }

        const Item& item = m_items.at(i);

        bool fromBom = false;
        QTextCodec* fromCodec = EncodingNames::resolve(item.fromEncoding, &fromBom);
        bool toBom = false;
        QTextCodec* toCodec = EncodingNames::resolve(item.toEncoding, &toBom);

        // 编码名不认识时不算"丢失"：真正转换时 worker 会明确报错
        if (!fromCodec || !toCodec) {
            ++checked;
            emit progress(checked, total, item.filePath);
            continue;
        }

        const QByteArray raw = readHead(item.filePath);
        if (raw.isNull()) {
            // 读不出来也不是字符集问题，交给转换阶段报错
            ++checked;
            emit progress(checked, total, item.filePath);
            continue;
        }

        QByteArray sourceBytes = raw;
        if (EncodingNames::writesBom(item.fromEncoding) && sourceBytes.startsWith("\xEF\xBB\xBF")) {
            sourceBytes.remove(0, 3);
        }

        const int lost = EncodingNames::unmappableCount(toCodec, fromCodec->toUnicode(sourceBytes));

        ++checked;
        if (lost > 0) {
            ++affected;
            totalLost += lost;
            emit fileAffected(item.filePath, lost);
        }
        emit progress(checked, total, item.filePath);
    }

    emit scanFinished(checked, affected, totalLost,
                      qMax(0, m_items.size() - checked), false);
}