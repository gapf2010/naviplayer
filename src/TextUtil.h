#pragma once

#include <QChar>
#include <QString>

// Text for searching: accents removed ("Beyoncé" -> "beyonce"), case folded
// and runs of whitespace collapsed, so the search ignores both.
inline QString foldForSearch(const QString &s)
{
    const QString decomposed = s.normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar c : decomposed) {
        const QChar::Category cat = c.category();
        if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining
            || cat == QChar::Mark_Enclosing)
            continue;
        out.append(c);
    }
    return out.toCaseFolded().simplified();
}
