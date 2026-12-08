#include "PreviewWorker.hpp"
#include "EncodingNames.hpp"

#include <QFile>
#include <QFileInfo>
#include <QTextCodec>

namespace {

// 预览最多读取的字节数：大文件不阻塞界面，也不占用过多内存
const int kPreviewBytes = 256 * 1024;

// 样例只需要几个，够判断是偶发还是整体不兼容
const int kSampleLength = 5;

QByteArray readHead(const QString& filePath, QString* error)
{
    QFile file(filePath);
    if (!file.open(QFile::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return QByteArray();
    }
    return file.read(kPreviewBytes);
}

} // namespace

PreviewWorker::PreviewWorker(const QString& filePath,
                             const QString& fromEncoding,
                             const QString& toEncoding,
                             QSharedPointer<QAtomicInt> cancelFlag)
    : m_filePath(filePath)
    , m_fromEncoding(fromEncoding)
    , m_toEncoding(toEncoding)
    , m_cancelFlag(cancelFlag)
{
    setAutoDelete(true);
    qRegisterMetaType<PreviewWorker::Result>("PreviewWorker::Result");
}

PreviewWorker::~PreviewWorker()
{
}

void PreviewWorker::run()
{
    Result result;
    result.fileSize = QFileInfo(m_filePath).size();

    if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        result.error = QStringLiteral("cancelled");
        emit finished(result);
        return;
    }

    bool fromBom = false;
    QTextCodec* fromCodec = EncodingNames::resolve(m_fromEncoding, &fromBom);
    if (!fromCodec) {
        result.error = m_fromEncoding;
        result.lostCount = -1;   // -1 表示"编码不支持"，由界面翻译成提示文本
        emit finished(result);
        return;
    }

    bool toBom = false;
    QTextCodec* toCodec = EncodingNames::resolve(m_toEncoding, &toBom);
    if (!toCodec) {
        result.error = m_toEncoding;
        result.lostCount = -2;
        emit finished(result);
        return;
    }

    QString readError;
    const QByteArray raw = readHead(m_filePath, &readError);
    if (raw.isNull() && !readError.isEmpty()) {
        result.error = readError;
        emit finished(result);
        return;
    }
    result.truncated = result.fileSize > kPreviewBytes;

    // 源侧：跳过 UTF-8 BOM 再解码，否则首行会带一个不可见字符
    QByteArray sourceBytes = raw;
    if (EncodingNames::writesBom(m_fromEncoding) && sourceBytes.startsWith("\xEF\xBB\xBF")) {
        sourceBytes.remove(0, 3);
    }
    result.sourceText = fromCodec->toUnicode(sourceBytes);

    // 目标侧：先按目标编码编码，再解码回来 —— 与真实转换的结果完全一致
    const QByteArray encoded = toCodec->fromUnicode(result.sourceText);
    result.targetText = toCodec->toUnicode(encoded);

    result.lostCount = EncodingNames::unmappableCount(toCodec, result.sourceText);
    if (result.lostCount > 0) {
        result.samples = EncodingNames::unmappableSamples(toCodec, result.sourceText, kSampleLength);
    }

    emit finished(result);
}