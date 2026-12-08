#ifndef PROGRESSDIALOG_HPP
#define PROGRESSDIALOG_HPP

#include <QDialog>

class QLabel;
class QProgressBar;
class QPushButton;

/**
 * 自带进度条的任务对话框。
 *
 * 为什么不用 QProgressDialog：它的 setValue() 在模态状态下会内部调用
 * QCoreApplication::processEvents()。这会让后台任务完成的信号在
 * "启动任务"的函数还没返回时就被处理，形成重入 ——
 * 表现出来就是点了转换要卡一秒多，且理论上可能重复启动下一阶段。
 *
 * 这里的 setValue() 只改控件，不碰事件循环，何时处理事件由调用方决定。
 */
class ProgressDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ProgressDialog(QWidget* parent = nullptr);

    void setTitle(const QString& title);
    void setStatus(const QString& status);

    // maximum <= 0 时显示为不确定进度（忙碌条）
    void setRange(int minimum, int maximum);
    void setValue(int value);

    int  maximum() const;
    int  value() const;

    // 剩余时间之类附加信息，单独一行，不会覆盖状态文本
    void setDetail(const QString& detail);

    void reset();

    // 等同于用户点了取消按钮（供自动化测试与快捷键复用）
    void requestCancel();

signals:
    void canceled();

private:
    QLabel*       ui_status;
    QLabel*       ui_detail;
    QProgressBar* ui_bar;
    QPushButton*  ui_cancel;
};

#endif   // PROGRESSDIALOG_HPP