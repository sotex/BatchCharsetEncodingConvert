#include "PreviewDialog.hpp"
#include "EncodingNames.hpp"

#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTextCodec>
#include <QVBoxLayout>

namespace {

// 读取文件开头的一段字节，供预览使用
QByteArray readHead(const QString& filePath, int maxBytes, QString* error)
{
    QFile file(filePath);
    if (!file.open(QFile::ReadOnly)) {
        if (error) {
            *error = QStringLiteral("Cannot open: %1").arg(file.errorString());
        }
        return QByteArray();
    }
    const QByteArray data = file.read(maxBytes);
    file.close();
    return data;
}

// 预览里展示的样例字符数，够看清问题即可
const int kSampleLength = 5;

} // namespace

PreviewDialog::PreviewDialog(const QString& filePath,
                             const QString& fromEncoding,
                             const QString& toEncoding,
                             QWidget* parent)
    : QDialog(parent)
    , m_filePath(filePath)
    , m_fromEncoding(fromEncoding)
    , m_toEncoding(toEncoding)
    , ui_summary(nullptr)
    , ui_warning(nullptr)
    , ui_tabs(nullptr)
    , ui_sourceView(nullptr)
    , ui_targetView(nullptr)
{
    setWindowTitle(tr("Conversion Preview" /* "转换预览" */));
    resize(820, 560);

    buildUi();

    QString error;
    if (!loadContent(&error)) {
        ui_sourceView->setPlainText(error);
        ui_targetView->setPlainText(error);
        ui_warning->setText(error);
        return;
    }
}

void PreviewDialog::buildUi()
{
    QVBoxLayout* layout = new QVBoxLayout(this);

    ui_summary = new QLabel(this);
    ui_summary->setText(
        tr("%1  ·  %2  →  %3" /* "%1  ·  %2  →  %3" */)
            .arg(QFileInfo(m_filePath).fileName(), m_fromEncoding, m_toEncoding));
    ui_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);

    ui_warning = new QLabel(this);
    ui_warning->setWordWrap(true);

    ui_tabs = new QTabWidget(this);

    ui_sourceView = new QPlainTextEdit(this);
    ui_sourceView->setReadOnly(true);
    ui_sourceView->setLineWrapMode(QPlainTextEdit::NoWrap);
    ui_sourceView->setPlaceholderText(tr("Decoded with the source encoding." /* "按源编码解码后的内容。" */));

    ui_targetView = new QPlainTextEdit(this);
    ui_targetView->setReadOnly(true);
    ui_targetView->setLineWrapMode(QPlainTextEdit::NoWrap);
    ui_targetView->setPlaceholderText(tr("What will be written, read back with the target encoding." /* "实际写入后按目标编码读回的内容。" */));

    ui_tabs->addTab(ui_sourceView, tr("Current Content" /* "当前内容" */));
    ui_tabs->addTab(ui_targetView, tr("After Conversion" /* "转换后" */));

    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    layout->addWidget(ui_summary);
    layout->addWidget(ui_warning);
    layout->addWidget(ui_tabs, 1);
    layout->addWidget(buttons);
}

bool PreviewDialog::loadContent(QString* error)
{
    bool fromBom = false;
    QTextCodec* fromCodec = EncodingNames::resolve(m_fromEncoding, &fromBom);
    if (!fromCodec) {
        if (error) {
            *error = tr("Unsupported source encoding: %1" /* "不支持的源编码：%1" */).arg(m_fromEncoding);
        }
        return false;
    }

    bool toBom = false;
    QTextCodec* toCodec = EncodingNames::resolve(m_toEncoding, &toBom);
    if (!toCodec) {
        if (error) {
            *error = tr("Unsupported target encoding: %1" /* "不支持的目标编码：%1" */).arg(m_toEncoding);
        }
        return false;
    }

    QByteArray raw = readHead(m_filePath, kPreviewBytes, error);
    if (raw.isNull() && error && !error->isEmpty()) {
        return false;
    }

    // 源侧：跳过 UTF-8 BOM 再解码，否则首行会带一个不可见字符
    QByteArray sourceBytes = raw;
    if (EncodingNames::writesBom(m_fromEncoding) && sourceBytes.startsWith("\xEF\xBB\xBF")) {
        sourceBytes.remove(0, 3);
    }
    const QString sourceText = fromCodec->toUnicode(sourceBytes);
    ui_sourceView->setPlainText(sourceText);

    // 目标侧：先按目标编码编码，再解码回来 —— 与真实转换的结果一致
    const QByteArray encoded = toCodec->fromUnicode(sourceText);
    ui_targetView->setPlainText(toCodec->toUnicode(encoded));

    const int lost = EncodingNames::unmappableCount(toCodec, sourceText);

    QStringList notes;
    const qint64 fileSize = QFileInfo(m_filePath).size();
    if (fileSize > kPreviewBytes) {
        notes.append(tr("Preview shows the first %1 KB of a %2 KB file." /* "仅预览前 %1 KB（文件共 %2 KB）。" */)
                         .arg(kPreviewBytes / 1024)
                         .arg(fileSize / 1024));
    }

    if (lost > 0) {
        // 举例说明具体丢了哪些字符，比只给个数字更容易判断严重程度
        const QStringList samples = EncodingNames::unmappableSamples(toCodec, sourceText, kSampleLength);

        ui_warning->setText(
            tr("Warning: %1 character(s) cannot be represented in %2 and will be written as '?'." /* "警告：有 %1 个字符无法用 %2 表示，会被写成 '?'。" */)
                .arg(lost)
                .arg(m_toEncoding)
            + (samples.isEmpty() ? QString()
                                 : QString("\n") + tr("Examples: %1" /* "例如：%1" */).arg(samples.join(", "))));
        ui_warning->setStyleSheet(QStringLiteral("color:#c02b2b;"));
        ui_tabs->setCurrentWidget(ui_targetView);
    }
    else {
        ui_warning->setText(tr("All characters can be represented in the target encoding." /* "所有字符都能用目标编码表示。" */));
        ui_warning->setStyleSheet(QString());
    }

    if (!notes.isEmpty()) {
        ui_summary->setToolTip(notes.join("\n"));
    }
    return true;
}

QString PreviewDialog::inspect(const QString& filePath,
                               const QString& fromEncoding,
                               const QString& toEncoding)
{
    bool fromBom = false;
    QTextCodec* fromCodec = EncodingNames::resolve(fromEncoding, &fromBom);
    bool toBom = false;
    QTextCodec* toCodec = EncodingNames::resolve(toEncoding, &toBom);
    if (!fromCodec || !toCodec) {
        return QString();
    }

    QString error;
    const QByteArray raw = readHead(filePath, kPreviewBytes, &error);
    if (raw.isNull()) {
        return QString();
    }

    QByteArray sourceBytes = raw;
    if (EncodingNames::writesBom(fromEncoding) && sourceBytes.startsWith("\xEF\xBB\xBF")) {
        sourceBytes.remove(0, 3);
    }

    const int lost = EncodingNames::unmappableCount(toCodec, fromCodec->toUnicode(sourceBytes));
    return lost > 0 ? QString::number(lost) : QString();
}