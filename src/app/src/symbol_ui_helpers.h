#pragma once

#include <QString>

namespace qucsse::app {

inline QString sanitizeSymbolFileName(const QString &id,
                                      const QString &fallbackBase = QStringLiteral("custom_symbol")) {
    QString out = id.trimmed();
    out.replace(QLatin1Char(':'), QLatin1Char('_'));
    out.replace(QLatin1Char('/'), QLatin1Char('_'));
    out.replace(QLatin1Char('\\'), QLatin1Char('_'));
    out.replace(QLatin1Char(' '), QLatin1Char('_'));
    if (out.isEmpty()) {
        out = fallbackBase;
    }
    if (!out.endsWith(QStringLiteral(".sym.json"), Qt::CaseInsensitive)) {
        out += QStringLiteral(".sym.json");
    }
    return out;
}

} // namespace qucsse::app
