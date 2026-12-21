#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace qucsse::core {

struct ComponentInstance {
    QString designator;
    QString symbolId;
    QStringList nodes;
    QString value;
};

class SchematicDocument {
public:
    explicit SchematicDocument(QString title = QStringLiteral("Untitled Circuit"));

    const QString &title() const;
    void setTitle(const QString &title);

    const QString &filePath() const;
    void setFilePath(const QString &filePath);

    const QList<ComponentInstance> &components() const;
    void addComponent(ComponentInstance component);
    void clearComponents();

    const QStringList &spiceDirectives() const;
    void addSpiceDirective(const QString &directive);
    void clearSpiceDirectives();

    QString generateSpiceNetlist() const;

    static SchematicDocument createStarterRcFilter();

private:
    QString m_title;
    QString m_filePath;
    QList<ComponentInstance> m_components;
    QStringList m_spiceDirectives;
};

} // namespace qucsse::core
