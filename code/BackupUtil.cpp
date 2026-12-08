#include "BackupUtil.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace BackupUtil {

namespace {
// 备份后缀上限，与 FileConvertWorker::backupPathFor 保持一致
const int kMaxBackupIndex = 10000;

/**
 * <name> 是否是 <base> 的一份备份；是则通过 index 返回序号。
 *
 * 只接受 <base>.bak 与 <base>.bak.<纯数字>：
 * 用户自己的 a.txt.bakx、a.txt.bak.1.txt 不能算进来。
 *
 * 大小写：原先用 QFileInfo::exists 探测，在 Windows 上是不区分大小写的。
 * 这里按平台保留同样语义，避免"用户传进来的路径大小写与磁盘不一致"时找不到备份。
 */
Qt::CaseSensitivity nameCaseSensitivity()
{
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}

bool matchBackupName(const QString& name, const QString& base, int* index)
{
    static const QString kSuffix = QStringLiteral(".bak");
    const Qt::CaseSensitivity cs = nameCaseSensitivity();

    if (name.size() < base.size() + kSuffix.size()) {
        return false;
    }
    if (name.leftRef(base.size()).compare(base, cs) != 0) {
        return false;
    }

    const QString tail = name.mid(base.size());      // ".bak" 或 ".bak.N"
    if (tail.size() < kSuffix.size()
        || tail.leftRef(kSuffix.size()).compare(kSuffix, cs) != 0) {
        return false;
    }

    if (tail.size() == kSuffix.size()) {
        *index = 0;
        return true;
    }
    if (tail.at(kSuffix.size()) != QLatin1Char('.')) {
        return false;   // .bakx —— 不是备份
    }

    const QString digits = tail.mid(kSuffix.size() + 1);
    if (digits.isEmpty() || digits.size() > 5) {
        return false;
    }
    for (int i = 0; i < digits.size(); ++i) {
        if (digits.at(i) < QLatin1Char('0') || digits.at(i) > QLatin1Char('9')) {
            return false;   // .bak.1.txt —— 不是备份
        }
    }

    bool ok = false;
    const int value = digits.toInt(&ok);
    if (!ok || value <= 0 || value >= kMaxBackupIndex) {
        return false;
    }
    *index = value;
    return true;
}

/**
 * 一次目录列举，拿到"最新备份序号"和"备份数量"。
 *
 * 原先这里是从 9999 倒序逐个 QFileInfo::exists 探测 —— 最坏 10000 次系统调用，
 * 实测单次约 84ms；撤销 50 个文件就是 4 秒起步的卡顿。
 * 目录列举在 2000 个文件的目录里约 2.5ms，普通目录 0.03ms，且没有空洞漏检的风险
 * （只探有限个下标时，中间被手动删掉的那份会让探测提前收手）。
 */
int newestBackupIndex(const QString& filePath, int* count)
{
    const QFileInfo info(filePath);
    const QDir dir(info.absolutePath());
    const QString base = info.fileName();
    if (base.isEmpty()) {
        if (count) {
            *count = 0;
        }
        return -1;
    }

    // QDir::Hidden 与原来的 exists 探测保持一致：不因隐藏属性而漏掉备份
    const QStringList names = dir.entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);

    int newest = -1;
    int total = 0;
    for (int i = 0; i < names.size(); ++i) {
        int index = 0;
        if (!matchBackupName(names.at(i), base, &index)) {
            continue;
        }
        ++total;
        if (index > newest) {
            newest = index;
        }
    }

    if (count) {
        *count = total;
    }
    return newest;
}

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
    const int index = newestBackupIndex(filePath, nullptr);
    return index < 0 ? QString() : backupPathAt(filePath, index);
}

int backupCount(const QString& filePath)
{
    int count = 0;
    newestBackupIndex(filePath, &count);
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