#include "ProgressDialog.hpp"

#include <QDialogButtonBox>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

ProgressDialog::ProgressDialog(QWidget* parent)
    : QDialog(parent)
    , ui_status(new QLabel(this))
    , ui_detail(new QLabel(this))
    , ui_bar(new QProgressBar(this))
    , ui_cancel(new QPushButton(tr("Cancel" /* "取消" */), this))
{
    setWindowModality(Qt::WindowModal);
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);

    ui_status->setMinimumWidth(360);
    ui_status->setWordWrap(true);
    ui_detail->setStyleSheet(QStringLiteral("color:#666;"));
    ui_detail->setWordWrap(true);

    ui_bar->setRange(0, 0);
    ui_bar->setTextVisible(true);

    QDialogButtonBox* buttons = new QDialogButtonBox(this);
    buttons->addButton(ui_cancel, QDialogButtonBox::RejectRole);
    connect(ui_cancel, &QPushButton::clicked, this, &ProgressDialog::requestCancel);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(8);
    layout->addWidget(ui_status);
    layout->addWidget(ui_bar);
    layout->addWidget(ui_detail);
    layout->addWidget(buttons);

    setMinimumWidth(420);
}

void ProgressDialog::setTitle(const QString& title)
{
    setWindowTitle(title);
}

void ProgressDialog::setStatus(const QString& status)
{
    ui_status->setText(status);
}

void ProgressDialog::setRange(int minimum, int maximum)
{
    // maximum <= 0 表示数量未知：QProgressBar 的 0..0 正好是忙碌条
    if (maximum <= 0) {
        ui_bar->setRange(0, 0);
    }
    else {
        ui_bar->setRange(minimum, maximum);
    }
}

void ProgressDialog::setValue(int value)
{
    // 只改数值，绝不调用 processEvents：这正是要绕开 QProgressDialog 的原因
    ui_bar->setValue(value);
}

int ProgressDialog::maximum() const
{
    return ui_bar->maximum();
}

int ProgressDialog::value() const
{
    return ui_bar->value();
}

void ProgressDialog::setDetail(const QString& detail)
{
    ui_detail->setText(detail);
}

void ProgressDialog::reset()
{
    ui_status->clear();
    ui_detail->clear();
    ui_bar->setRange(0, 0);
    ui_bar->setValue(0);
    ui_cancel->setEnabled(true);
}

void ProgressDialog::requestCancel()
{
    if (!ui_cancel->isEnabled()) {
        return;   // 已经点过，不重复发信号
    }
    ui_cancel->setEnabled(false);
    ui_status->setText(tr("Cancelling..." /* "正在取消..." */));
    emit canceled();
}