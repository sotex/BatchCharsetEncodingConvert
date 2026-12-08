#include "EncodingNames.hpp"

#include <QTextCodec>

namespace EncodingNames {

QTextCodec* resolve(const QString& name, bool* withBom)
{
    if (withBom) {
        *withBom = false;
    }

    const QString upper = name.trimmed().toUpper();

    // "UTF-8 BOM" 不是 QTextCodec 认识的名字，单独处理
    if (upper == QLatin1String("UTF-8 BOM")) {
        if (withBom) {
            *withBom = true;
        }
        return QTextCodec::codecForName("UTF-8");
    }

    if (upper == QLatin1String("GB2312")) {
        return QTextCodec::codecForName("GBK");
    }
    if (upper == QLatin1String("SHIFT_JIS")) {
        return QTextCodec::codecForName("Shift-JIS");
    }
    if (upper == QLatin1String("ASCII")) {
        return QTextCodec::codecForName("ISO-8859-1");
    }

    return QTextCodec::codecForName(name.trimmed().toLatin1().constData());
}

bool writesBom(const QString& name)
{
    return name.trimmed().toUpper() == QLatin1String("UTF-8 BOM");
}

int unmappableCount(QTextCodec* codec, const QString& text)
{
    if (!codec || text.isEmpty()) {
        return 0;
    }

    // Qt 遇到目标编码无法表示的字符时不会返回空，而是输出 '?'，
    // 只有 ConverterState 里的 invalidChars 才是准确计数。
    QTextCodec::ConverterState bulk;
    codec->fromUnicode(text.constData(), text.size(), &bulk);
    if (bulk.invalidChars == 0) {
        return 0;
    }

    // invalidChars 按 UTF-16 单元累计，代理对（emoji、扩展区汉字）会被算成 2。
    // 只在确实存在丢失时，按码点重数一遍，保证报给用户的是"字符数"。
    const int length = text.size();
    int count = 0;
    for (int i = 0; i < length; ) {
        int step = 1;
        if (text.at(i).isHighSurrogate() && i + 1 < length && text.at(i + 1).isLowSurrogate()) {
            step = 2;
        }
        QTextCodec::ConverterState one;
        codec->fromUnicode(text.constData() + i, step, &one);
        if (one.invalidChars > 0) {
            ++count;
        }
        i += step;
    }
    return count;
}

QStringList unmappableSamples(QTextCodec* codec, const QString& text, int maxSamples)
{
    QStringList samples;
    if (!codec || maxSamples <= 0) {
        return samples;
    }

    // 只为给出几个具体例子，最多找到 maxSamples 个就停
    const int length = text.size();
    for (int i = 0; i < length && samples.size() < maxSamples; ) {
        int step = 1;
        const QChar ch = text.at(i);
        if (ch.isHighSurrogate() && i + 1 < length && text.at(i + 1).isLowSurrogate()) {
            step = 2;
        }

        QTextCodec::ConverterState state;
        codec->fromUnicode(text.constData() + i, step, &state);
        if (state.invalidChars > 0) {
            const uint codePoint = (step == 2) ? QChar::surrogateToUcs4(ch, text.at(i + 1))
                                               : uint(ch.unicode());
            const QString hex = QString("%1").arg(codePoint, step == 2 ? 5 : 4, 16, QChar('0')).toUpper();
            samples.append(QString("'%1' (U+%2)").arg(text.mid(i, step), hex));
        }
        i += step;
    }
    return samples;
}

} // namespace EncodingNames