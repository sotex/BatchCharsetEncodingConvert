#include "PreviewDialog.hpp"
#include "PreviewWorker.hpp"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QThreadPool>
#include <QVBoxLayout>

namespace {
const int kPreviewBytes = 256 * 1024;
}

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
    , m_pool(new QThreadPool(this))
    , m_cancelFlag(QSharedPointer<QAtomicInt>::create(0))
{
    setWindowTitle(tr("Conversion Preview" /* "转换预览" */));
    resize(820, 560);

    buildUi();

    ui_sourceView->setPlainText(tr("Reading..." /* "正在读取..." */));
    ui_targetView->setPlainText(tr("Reading..." /* "正在读取..." */));

    // 单文件预览：一个线程足够，不与主界面的转换任务抢线程
    m_pool->setMaxThreadCount(1);

    PreviewWorker* worker = new PreviewWorker(m_filePath, m_fromEncoding, m_toEncoding, m_cancelFlag);
    connect(worker, &PreviewWorker::finished, this, &PreviewDialog::onContentReady);
    m_pool->start(worker);
}

PreviewDialog::~PreviewDialog()
{
    // 关闭对话框时通知后台停止；pool 析构会等 worker 退出，避免回调打到已销毁的对象
    if (m_cancelFlag) {
        m_cancelFlag->storeRelaxed(1);
    }
    m_pool->waitForDone();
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

void PreviewDialog::showError(const QString& message)
{
    ui_sourceView->setPlainText(message);
    ui_targetView->setPlainText(message);
    ui_warning->setText(message);
    ui_warning->setStyleSheet(QStringLiteral("color:#c02b2b;"));
}

void PreviewDialog::onContentReady(const PreviewWorker::Result& result)
{
    // 取消或对话框已关闭时不再更新界面
    if (!isVisible() && m_cancelFlag && m_cancelFlag->loadRelaxed() != 0) {
        return;
    }

    if (result.lostCount == -1) {
        showError(tr("Unsupported source encoding: %1" /* "不支持的源编码：%1" */).arg(result.error));
        return;
    }
    if (result.lostCount == -2) {
        showError(tr("Unsupported target encoding: %1" /* "不支持的目标编码：%1" */).arg(result.error));
        return;
    }
    if (!result.error.isEmpty()) {
        showError(tr("Cannot read the file: %1" /* "无法读取文件：%1" */).arg(result.error));
        return;
    }

    ui_sourceView->setPlainText(result.sourceText);
    ui_targetView->setPlainText(result.targetText);

    if (result.truncated) {
        ui_summary->setToolTip(
            tr("Preview shows the first %1 KB of a %2 KB file." /* "仅预览前 %1 KB（文件共 %2 KB）。" */)
                .arg(kPreviewBytes / 1024)
                .arg(result.fileSize / 1024));
    }

    if (result.lostCount > 0) {
        ui_warning->setText(
            tr("Warning: %1 character(s) cannot be represented in %2 and will be written as '?'." /* "警告：有 %1 个字符无法用 %2 表示，会被写成 '?'。" */)
                .arg(result.lostCount)
                .arg(m_toEncoding)
            + (result.samples.isEmpty()
                   ? QString()
                   : QString("\n") + tr("Examples: %1" /* "例如：%1" */).arg(result.samples.join(", "))));
        ui_warning->setStyleSheet(QStringLiteral("color:#c02b2b;"));
        ui_tabs->setCurrentWidget(ui_targetView);
    }
    else {
        ui_warning->setText(tr("All characters can be represented in the target encoding." /* "所有字符都能用目标编码表示。" */));
        ui_warning->setStyleSheet(QString());
    }
}