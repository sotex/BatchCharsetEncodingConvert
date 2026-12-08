#ifndef PREVIEWDIALOG_HPP
#define PREVIEWDIALOG_HPP

#include "PreviewWorker.hpp"

#include <QDialog>
#include <QAtomicInt>
#include <QSharedPointer>

class QLabel;
class QPlainTextEdit;
class QTabWidget;
class QThreadPool;

/**
 * 转换预览：转换前先看会发生什么。
 *
 * 两个视图对照：
 *  - 按源编码解码后的内容（转换后应当读起来一样）
 *  - 按目标编码实际写出的字节再解码回来的内容（字符丢失会直接显示为 ?）
 * 无法映射的字符数量与样例单独提示，避免"转完才发现丢字"。
 *
 * 内容在后台线程计算，窗口先用"正在读取"占位，大文件也不会看起来像卡死。
 */
class PreviewDialog : public QDialog
{
    Q_OBJECT

public:
    PreviewDialog(const QString& filePath,
                  const QString& fromEncoding,
                  const QString& toEncoding,
                  QWidget* parent = nullptr);
    ~PreviewDialog() override;

private slots:
    void onContentReady(const PreviewWorker::Result& result);

private:
    void buildUi();
    void showError(const QString& message);

    QString     m_filePath;
    QString     m_fromEncoding;
    QString     m_toEncoding;

    QLabel*         ui_summary;
    QLabel*         ui_warning;
    QTabWidget*     ui_tabs;
    QPlainTextEdit* ui_sourceView;
    QPlainTextEdit* ui_targetView;

    QThreadPool*                m_pool;
    QSharedPointer<QAtomicInt>  m_cancelFlag;
};

#endif   // PREVIEWDIALOG_HPP