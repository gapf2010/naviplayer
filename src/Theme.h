#pragma once

#include <QString>

// "auto" follows the desktop's light/dark setting (and live changes to it);
// "light" and "dark" force a scheme with Qt's Fusion style.
namespace Theme {
void captureNative(); // call once at startup, before apply()
void apply(const QString &mode);
}
