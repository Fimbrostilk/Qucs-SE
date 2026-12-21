#pragma once

#include "qucsse/core/schematic_document.h"

#include <QMap>
#include <QString>
#include <QStringList>
#include <QWidget>

class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace qucsse::app {

class PropertyInspectorWidget : public QWidget {
    Q_OBJECT

public:
    explicit PropertyInspectorWidget(QWidget *parent = nullptr);

    void showComponent(const core::ComponentInstance &comp);
    void showLabel(const core::NetLabel &label);
    void clearSelection();
    void setDocumentMetadata(const QString &title, const QStringList &directives);

signals:
    void componentEdited(const QString &compId,
                         const QString &designator,
                         const QMap<QString, QString> &params);
    void labelEdited(const QString &labelId, const QString &name);
    void documentMetadataEdited(const QString &title, const QStringList &directives);

private slots:
    void onApplySelection();
    void onApplyDirectives();

private:
    enum class SelectionKind { None, Component, Label };

    SelectionKind m_selectionKind = SelectionKind::None;
    QString m_activeId;
    QMap<QString, QString> m_activeParams;

    QGroupBox *m_selectionGroup = nullptr;
    QLabel *m_selectionInfoLabel = nullptr;
    QLineEdit *m_designatorEdit = nullptr;
    QLineEdit *m_valueEdit = nullptr;
    QPushButton *m_applySelectionBtn = nullptr;

    QLineEdit *m_titleEdit = nullptr;
    QPlainTextEdit *m_directivesEdit = nullptr;
};

} // namespace qucsse::app
