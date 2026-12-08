#ifndef BACKUPUTIL_HPP
#define BACKUPUTIL_HPP

#include <QString>

/**
 * .bak / .bak.N 备份的查找与恢复。
 *
 * FileConvertWorker 每次覆盖前写 .bak，重名时递增为 .bak.1、.bak.2 …，
 * 因此"最新的一份备份"就是上一次转换前的原始内容，恢复它即是一步撤销。
 */
namespace BackupUtil {

// 返回该文件最新的一份备份；没有备份时返回空串
QString newestBackup(const QString& filePath);

// 该文件存在几份备份
int backupCount(const QString& filePath);

/**
 * 用最新备份覆盖原文件，并把备份文件消耗掉（移回原位）。
 * 成功后 usedBackup 为被使用的备份路径。
 * 备份被删除（而不是留着）是刻意的：撤销只回退一步，避免反复"恢复"到同一状态。
 */
bool restore(const QString& filePath, QString* usedBackup, QString* error);

} // namespace BackupUtil

#endif   // BACKUPUTIL_HPP