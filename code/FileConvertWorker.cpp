#include "FileConvertWorker.hpp"
#include "EncodingNames.hpp"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextCodec>
#include <QTextStream>
#include <QDebug>

FileConvertWorker::FileConvertWorker(const QString& filePath,
                                       const QString& fromEncoding,
                                       const QString& toEncoding,
                                       bool createBackup,
                                       QSharedPointer<QAtomicInt> cancelFlag)
    : m_filePath(filePath)
    , m_fromEncoding(fromEncoding)
    , m_toEncoding(toEncoding)
    , m_createBackup(createBackup)
    , m_cancelFlag(cancelFlag)
{
    setAutoDelete(true);
}

FileConvertWorker::~FileConvertWorker()
{
}

void FileConvertWorker::run()
{
    if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        emit taskFinished();
        return;
    }

    // 源编码必须能识别，否则读出来的内容本身就是坏的
    bool fromBom = false;
    QTextCodec* fromCodec = EncodingNames::resolve(m_fromEncoding, &fromBom);
    if (!fromCodec) {
        const QString reason = QString("Unsupported source encoding: %1").arg(m_fromEncoding);
        emit conversionError(m_filePath, reason);
        emit progressUpdated(0, 1, m_filePath);
        emit taskFinished();
        return;
    }

    bool toBom = false;
    QTextCodec* toCodec = EncodingNames::resolve(m_toEncoding, &toBom);
    if (!toCodec) {
        const QString reason = QString("Unsupported target encoding: %1").arg(m_toEncoding);
        emit conversionError(m_filePath, reason);
        emit progressUpdated(0, 1, m_filePath);
        emit taskFinished();
        return;
    }

    // 备份
    QString backupPath;
    if (m_createBackup) {
        QString backupError;
        if (!backupFile(m_filePath, &backupPath, &backupError)) {
            emit conversionError(m_filePath, "Backup failed: " + backupError);
            emit progressUpdated(0, 1, m_filePath);
            emit taskFinished();
            return;
        }
    }

    if (m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        emit taskFinished();
        return;
    }

    // 转换
    QString error;
    if (convertFile(m_filePath, fromCodec, toCodec, toBom, &error)) {
        emit fileConverted(m_filePath, backupPath);
        emit progressUpdated(1, 0, m_filePath);
    }
    else {
        emit conversionError(m_filePath, error);
        emit progressUpdated(0, 1, m_filePath);
    }
    emit taskFinished();
}

QString FileConvertWorker::backupPathFor(const QString& filePath)
{
    const QString backupPath = filePath + ".bak";

    // 不覆盖已有备份：依次尝试 .bak / .bak.1 / .bak.2 ...
    if (!QFile::exists(backupPath)) {
        return backupPath;
    }
    for (int i = 1; i < 10000; ++i) {
        const QString candidate = QString("%1.%2").arg(backupPath).arg(i);
        if (!QFile::exists(candidate)) {
            return candidate;
        }
    }
    return QString();
}

bool FileConvertWorker::backupFile(const QString& filePath, QString* backupPath, QString* error)
{
    const QString target = backupPathFor(filePath);
    if (target.isEmpty()) {
        if (error) {
            *error = "too many existing backups";
        }
        return false;
    }
    if (!QFile::copy(filePath, target)) {
        if (error) {
            *error = QString("cannot copy to %1").arg(target);
        }
        return false;
    }
    if (backupPath) {
        *backupPath = target;
    }
    return true;
}

bool FileConvertWorker::convertFile(const QString& filePath,
                                    QTextCodec* fromCodec,
                                    QTextCodec* toCodec,
                                    bool writeBom,
                                    QString* error)
{
    QFile in(filePath);
    // 不使用 QFile::Text：避免 Windows 上自动改写行尾，只做编码转换
    if (!in.open(QFile::ReadOnly)) {
        if (error) {
            *error = "Cannot open for reading: " + in.errorString();
        }
        return false;
    }

    QTextStream reader(&in);
    reader.setCodec(fromCodec);
    const QString content = reader.readAll();
    in.close();

    // QSaveFile 先写临时文件，commit() 时才替换原文件；
    // 中途失败（磁盘满 / 被中断）原文件保持不变。
    QSaveFile out(filePath);
    out.setDirectWriteFallback(true);
    if (!out.open(QFile::WriteOnly)) {
        if (error) {
            *error = "Cannot open for writing: " + out.errorString();
        }
        return false;
    }

    QTextStream writer(&out);
    writer.setCodec(toCodec);
    writer.setGenerateByteOrderMark(writeBom);
    writer << content;
    writer.flush();

    if (writer.status() != QTextStream::Ok) {
        if (error) {
            *error = "Write error";
        }
        out.cancelWriting();
        return false;
    }

    if (!out.commit()) {
        if (error) {
            *error = "Commit failed: " + out.errorString();
        }
        return false;
    }

    return true;
}