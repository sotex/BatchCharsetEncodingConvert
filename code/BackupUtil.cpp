#include "BackupUtil.hpp"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace BackupUtil {

namespace {
// 备份后缀上限与 FileConvertWorker::backupPathFor 保持一致
const int kMaxBackupIndex = 10000;

QString backupPathAt(const QString& filePath, int index)
{
    if (index <= 0) {
        return filePath + QStringLiteral(".bak");
    }
    return QStringLiteral("%1.bak.%2").arg(filePath).arg(index);
}
} // namespace

QString newestBackup(const QString& filePath)
{
    // .bak 是第 0 份，之后从 .bak.1 递增；倒序找第一个存在的即最新
    for (int index = kMaxBackupIndex - 1; index >= 0; --index) {
        const QString candidate = backupPathAt(filePath, index);
        if (QFileInfo::exists(candidate)) {
            // 索引不连续（例如用户手动删过中间某份）时，继续往前找会漏；
            // 这里只要找到最大的一个就算最新，符合预期
            return candidate;
        }
    }
    return QString();
}

int backupCount(const QString& filePath)
{
    int count = 0;
    for (int index = 0; index < kMaxBackupIndex; ++index) {
        if (!QFileInfo::exists(backupPathAt(filePath, index))) {
            // 第 0 份可能被用户删掉而后面还在，不能提前 break
            if (index == 0) {
                continue;
            }
            break;
        }
        ++count;
    }
    return count;
}

bool restore(const QString& filePath, QString* usedBackup, QString* error)
{
    const QString backup = newestBackup(filePath);
    if (backup.isEmpty()) {
        if (error) {
            *error = QStringLiteral("No backup found");
        }
        return false;
    }

    QFile in(backup);
    if (!in.open(QFile::ReadOnly)) {
        if (error) {
            *error = QStringLiteral("Cannot read backup: %1").arg(in.errorString());
        }
        return false;
    }
    const QByteArray data = in.readAll();
    in.close();

    // 与原文件写入保持一致：QSaveFile 原子替换，中途失败原文件不受影响
    QSaveFile out(filePath);
    out.setDirectWriteFallback(true);
    if (!out.open(QFile::WriteOnly)) {
        if (error) {
            *error = QStringLiteral("Cannot open for writing: %1").arg(out.errorString());
        }
        return false;
    }
    if (out.write(data) != data.size()) {
        if (error) {
            *error = QStringLiteral("Write error");
        }
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        if (error) {
            *error = QStringLiteral("Commit failed: %1").arg(out.errorString());
        }
        return false;
    }

    // 撤销只回退一步：用掉的备份销毁，避免同一份被反复"恢复"
    QFile::remove(backup);

    if (usedBackup) {
        *usedBackup = backup;
    }
    return true;
}

} // namespace BackupUtil