#include "Theme.h"

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QStyle>
#include <QStyleHints>

namespace {

QString g_nativeStyle;

QPalette makePalette(bool dark)
{
    QPalette p;
    auto set = [&p](QPalette::ColorRole role, const char *active, const char *disabled = nullptr) {
        p.setColor(QPalette::All, role, QColor(active));
        if (disabled)
            p.setColor(QPalette::Disabled, role, QColor(disabled));
    };
    if (dark) {
        set(QPalette::Window, "#1e1f22");
        set(QPalette::WindowText, "#e6e7ea", "#6b6f75");
        set(QPalette::Base, "#17181b");
        set(QPalette::AlternateBase, "#222327");
        set(QPalette::ToolTipBase, "#2a2c31");
        set(QPalette::ToolTipText, "#e6e7ea");
        set(QPalette::PlaceholderText, "#9a9ea6");
        set(QPalette::Text, "#e6e7ea", "#6b6f75");
        set(QPalette::Button, "#2a2c31");
        set(QPalette::ButtonText, "#e6e7ea", "#6b6f75");
        set(QPalette::BrightText, "#ff6b6b");
        set(QPalette::Light, "#3a3d43");
        set(QPalette::Midlight, "#313338");
        set(QPalette::Mid, "#26282c");
        set(QPalette::Dark, "#141518");
        set(QPalette::Shadow, "#000000");
        set(QPalette::Highlight, "#2f6fde", "#3a3d43");
        set(QPalette::HighlightedText, "#ffffff");
        set(QPalette::Link, "#7fa8f0");
        set(QPalette::LinkVisited, "#a98ff0");
    } else {
        set(QPalette::Window, "#f4f4f2");
        set(QPalette::WindowText, "#1c1c1e", "#9a9ea6");
        set(QPalette::Base, "#ffffff");
        set(QPalette::AlternateBase, "#f0f0ee");
        set(QPalette::ToolTipBase, "#ffffff");
        set(QPalette::ToolTipText, "#1c1c1e");
        set(QPalette::PlaceholderText, "#5f6368");
        set(QPalette::Text, "#1c1c1e", "#9a9ea6");
        set(QPalette::Button, "#f4f4f2");
        set(QPalette::ButtonText, "#1c1c1e", "#9a9ea6");
        set(QPalette::BrightText, "#c62828");
        set(QPalette::Light, "#ffffff");
        set(QPalette::Midlight, "#ececea");
        set(QPalette::Mid, "#c9c9c5");
        set(QPalette::Dark, "#a0a09c");
        set(QPalette::Shadow, "#6b6b68");
        set(QPalette::Highlight, "#2f6fde", "#c9c9c5");
        set(QPalette::HighlightedText, "#ffffff");
        set(QPalette::Link, "#1f4fa8");
        set(QPalette::LinkVisited, "#5b3fa8");
    }
    return p;
}

} // namespace

namespace Theme {

void captureNative()
{
    if (QApplication::style())
        g_nativeStyle = QApplication::style()->name();
}

void apply(const QString &mode)
{
    QStyleHints *hints = QGuiApplication::styleHints();
    if (mode == QLatin1String("light") || mode == QLatin1String("dark")) {
        const bool dark = mode == QLatin1String("dark");
        hints->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
        // Native styles don't all honour a forced scheme, Fusion does.
        QApplication::setStyle(QStringLiteral("Fusion"));
        QApplication::setPalette(makePalette(dark));
    } else {
        hints->unsetColorScheme();
        if (!g_nativeStyle.isEmpty())
            QApplication::setStyle(g_nativeStyle);
        QApplication::setPalette(QPalette()); // back to the desktop's own palette
    }
}

} // namespace Theme
