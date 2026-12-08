#include "Widget.hpp"
#include <QApplication>
#include <QStyleFactory>
#include <QTranslator>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    // QSettings 需要组织和应用名，否则会写到 "Unknown Organization" 下
    QCoreApplication::setOrganizationName(QStringLiteral("BatchCharsetConvert"));
    QCoreApplication::setApplicationName(QStringLiteral("BatchCharsetConvert"));

    // 设置Fusion样式
    a.setStyle(QStyleFactory::create("Fusion"));

    // 按平台语言加载翻译：系统是中文才加载 zh_CN，其余语言回落到英文原文
    QTranslator qtTranslator;
    QTranslator appTranslator;

    const QLocale locale = QLocale::system();
    if (locale.language() == QLocale::Chinese) {
        // Qt 自带控件的翻译（对话框按钮等）
        const QString qtTrPath = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
        if (qtTranslator.load(locale, QStringLiteral("qtbase"), QStringLiteral("_"), qtTrPath)) {
            a.installTranslator(&qtTranslator);
        }
        if (appTranslator.load(QStringLiteral(":/translations/zh_CN.qm"))) {
            a.installTranslator(&appTranslator);
        }
    }

    Widget w;
    w.show();

    return a.exec();
}