#ifndef PREVIEWDIALOG_HPP
#define PREVIEWDIALOG_HPP

#include <QDialog>

class QLabel;
class QPlainTextEdit;
class QTabWidget;
class QTextCodec;

/**
 * 转换预览：转换前先看会发生什么。
 *
 * 两个视图对照：
 *  - 按源编码解码后的内容（转换后应当读起来一样）
 *  - 按目标编码实际写出的字节再解码回来的内容（字符丢失会直接显示为 ?）
 * 无法映射的字符数量与样例单独提示，避免"转完才发现丢字"。
 */
class PreviewDialog : public QDialog
{
    Q_OBJECT

public:
    PreviewDialog(const QString& filePath,
                  const QString& fromEncoding,
                  const QString& toEncoding,
                  QWidget* parent = nullptr);

    // 供批量预览使用：只解析并返回告警，不弹出窗口
    static QString inspect(const QString& filePath,
                           const QString& fromEncoding,
                           const QString& toEncoding);

private:
    void buildUi();
    bool loadContent(QString* error);

    QString     m_filePath;
    QString     m_fromEncoding;
    QString     m_toEncoding;

    QLabel*         ui_summary;
    QLabel*         ui_warning;
    QTabWidget*     ui_tabs;
    QPlainTextEdit* ui_sourceView;
    QPlainTextEdit* ui_targetView;

    // 预览最多读取的字节数：大文件不阻塞界面
    static const int kPreviewBytes = 256 * 1024;
};

#endif   // PREVIEWDIALOG_HPP