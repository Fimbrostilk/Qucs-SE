#pragma once

#include "qucsse/core/symbol_definition.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace qucsse::core {

class SymbolLibrary {
public:
    int loadDirectory(const QString &dirPath, QStringList *errors = nullptr);
    int loadDefaultSearchPaths(QStringList *errors = nullptr);
    int loadAllSearchPaths(const QStringList &extraPaths = {}, QStringList *errors = nullptr);

    void registerSymbol(SymbolDefinition symbol);
    void clear();

    int count() const { return static_cast<int>(m_symbols.size()); }
    const SymbolDefinition *find(const QString &symbolId) const;
    QList<SymbolDefinition> allSymbols() const;
    QList<SymbolDefinition> search(const QString &query) const;
    QStringList categories() const;
    QList<SymbolDefinition> symbolsInCategory(const QString &category) const;

    static QStringList defaultSearchPaths();
    static QString defaultUserSymbolsDir();

private:
    QMap<QString, SymbolDefinition> m_symbols;
};

} // namespace qucsse::core
