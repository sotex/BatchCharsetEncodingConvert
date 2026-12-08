#include "ReportWriter.hpp"

#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QTextStream>

namespace ReportWriter {

namespace {

// RFC 4180：含逗号、引号、换行的字段整体加引号，内部引号重复一次
QString quoteField(const QString& value)
{
    const bool needsQuote = value.contains(QLatin1Char(','))
                            || value.contains(QLatin1Char('"'))
                            || value.contains(QLatin1Char('\n'))
                            || value.contains(QLatin1Char('\r'));

    if (!needsQuote) {
        return value;
    }

    QString escaped = value;
    escaped.replace(QLatin1String("\""), QLatin1String("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString joinRow(const QStringList& fields)
{
    QStringList quoted;
    quoted.reserve(fields.size());
    for (const QString& field : fields) {
        quoted.append(quoteField(field));
    }
    return quoted.join(QLatin1Char(',')) + QLatin1String("\r\n");
}

} // namespace

bool write(const QString& csvPath, const QVector<Row>& rows, QString* error)
{
    QSaveFile out(csvPath);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = out.errorString();
        }
        return false;
    }

    // Excel 识别 UTF-8 需要 BOM，否则中文会显示成乱码
    out.write("\xEF\xBB\xBF");

    QTextStream stream(&out);
    stream.setCodec("UTF-8");
    stream << joinRow({"File Name", "Path", "Size", "Source Encoding",
                       "Target Encoding", "Status", "Detail"});

    for (const Row& row : rows) {
        stream << joinRow({row.fileName, row.filePath, row.size, row.fromEncoding,
                           row.toEncoding, row.status, row.detail});
    }

    stream.flush();
    if (stream.status() != QTextStream::Ok) {
        if (error) {
            *error = QStringLiteral("Write error");
        }
        out.cancelWriting();
        return false;
    }

    if (!out.commit()) {
        if (error) {
            *error = out.errorString();
        }
        return false;
    }
    return true;
}

QString suggestedFileName(const QString& dirPath, const QString& prefix)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString name = QStringLiteral("%1-%2.csv").arg(prefix, stamp);
    return QDir(dirPath).filePath(name);
}

} // namespace ReportWriter