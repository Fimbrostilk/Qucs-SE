#include "qucsse/core/symbol_library.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QSet>

#include <algorithm>

namespace qucsse::core {

QStringList SymbolLibrary::defaultSearchPaths() {
    QStringList paths;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        paths << QDir(appDir).filePath(QStringLiteral("symbols"));
        paths << QDir(appDir).filePath(QStringLiteral("../share/qucs-se/symbols"));
    }
#ifdef QUCSSE_SOURCE_SYMBOLS_DIR
    paths << QStringLiteral(QUCSSE_SOURCE_SYMBOLS_DIR);
#endif
    paths << QDir::current().filePath(QStringLiteral("symbols"));
    paths.removeDuplicates();
    return paths;
}

int SymbolLibrary::loadDirectory(const QString &dirPath, QStringList *errors) {
    QDir dir(dirPath);
    if (!dir.exists()) {
        return 0;
    }

    int loadedCount = 0;
    QDirIterator it(dirPath, {QStringLiteral("*.sym.json")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString filePath = it.next();
        QString err;
        auto sym = SymbolDefinition::loadFromFile(filePath, &err);
        if (sym.has_value()) {
            registerSymbol(std::move(*sym));
            ++loadedCount;
        } else if (errors && !err.isEmpty()) {
            errors->push_back(err);
        }
    }
    return loadedCount;
}

int SymbolLibrary::loadDefaultSearchPaths(QStringList *errors) {
    int total = 0;
    for (const QString &path : defaultSearchPaths()) {
        if (QDir(path).exists()) {
            total += loadDirectory(path, errors);
            if (!m_symbols.isEmpty()) {
                break;
            }
        }
    }
    return total;
}

void SymbolLibrary::registerSymbol(SymbolDefinition symbol) {
    const QString key = symbol.id;
    m_symbols.insert(key, std::move(symbol));
}

void SymbolLibrary::clear() {
    m_symbols.clear();
}

const SymbolDefinition *SymbolLibrary::find(const QString &symbolId) const {
    const auto it = m_symbols.constFind(symbolId);
    if (it == m_symbols.constEnd()) {
        return nullptr;
    }
    return &(*it);
}

QList<SymbolDefinition> SymbolLibrary::allSymbols() const {
    QList<SymbolDefinition> list = m_symbols.values();
    std::sort(list.begin(), list.end(), [](const SymbolDefinition &a, const SymbolDefinition &b) {
        if (a.category != b.category) {
            return a.category < b.category;
        }
        return a.name < b.name;
    });
    return list;
}

QStringList SymbolLibrary::categories() const {
    QSet<QString> cats;
    for (const auto &sym : m_symbols) {
        cats.insert(sym.category);
    }
    QStringList list = cats.values();
    std::sort(list.begin(), list.end());
    return list;
}

QList<SymbolDefinition> SymbolLibrary::symbolsInCategory(const QString &category) const {
    QList<SymbolDefinition> list;
    for (const auto &sym : m_symbols) {
        if (sym.category == category) {
            list.push_back(sym);
        }
    }
    std::sort(list.begin(), list.end(),
              [](const SymbolDefinition &a, const SymbolDefinition &b) { return a.name < b.name; });
    return list;
}

} // namespace qucsse::core
