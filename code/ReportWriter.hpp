#ifndef REPORTWRITER_HPP
#define REPORTWRITER_HPP

#include <QString>
#include <QStringList>
#include <QVector>

/**
 * 转换结果报告（CSV）。
 *
 * 用途：把本次转换的清单落盘，方便事后核对、或交给脚本继续处理。
 * 注意两点：
 *  - 用 UTF-8 BOM 写出，否则 Excel 打开中文路径会乱码
 *  - 字段里的引号、逗号、换行按 RFC 4180 转义，避免列错位
 */
namespace ReportWriter {

struct Row
{
    QString fileName;
    QString filePath;
    QString size;
    QString fromEncoding;
    QString toEncoding;
    QString status;
    QString detail;      // 失败原因 / 备份路径等补充信息
};

// 写出 CSV；失败时返回 false 并填充 error
bool write(const QString& csvPath, const QVector<Row>& rows, QString* error);

// 生成建议的文件名（含时间戳），放在 dirPath 下
QString suggestedFileName(const QString& dirPath, const QString& prefix);

} // namespace ReportWriter

#endif   // REPORTWRITER_HPP