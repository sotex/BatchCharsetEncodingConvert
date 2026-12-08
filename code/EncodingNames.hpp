#ifndef ENCODINGNAMES_HPP
#define ENCODINGNAMES_HPP

#include <QString>
#include <QStringList>

class QTextCodec;

/**
 * 编码名解析与能力查询。
 *
 * 转换、预览两处必须用同一套解析规则，
 * 否则会出现"预览正常但转换写坏"的情况，所以统一收在这里。
 */
namespace EncodingNames {

// 解析编码名，并通过 withBom 返回是否需要写 BOM。
// 返回 nullptr 表示 Qt 不支持该编码 —— 调用方必须报错，不能静默退回本地编码。
QTextCodec* resolve(const QString& name, bool* withBom = nullptr);

// 该编码名是否要求写 BOM（目前只有 "UTF-8 BOM"）
bool writesBom(const QString& name);

// 统计 text 中有多少字符无法用 codec 表示（转换时会被替换成 '?'）。
// 注意：不能用 "fromUnicode 结果为空" 来判断 —— Qt 对无法映射的字符
// 会照样输出 '?'，只有 ConverterState::invalidChars 才如实记录。
int unmappableCount(QTextCodec* codec, const QString& text);

// 取出前 maxSamples 个无法映射的字符，便于向用户举例说明
QStringList unmappableSamples(QTextCodec* codec, const QString& text, int maxSamples = 5);

} // namespace EncodingNames

#endif   // ENCODINGNAMES_HPP