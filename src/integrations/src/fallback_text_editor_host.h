#pragma once

#include "qucsse/integrations/text_editor_host.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QToolButton;
class QWidget;

namespace qucsse::integrations {

class PortableCodeEditor;

class FallbackTextEditorHost final : public ITextEditorHost {
    Q_OBJECT

public:
    explicit FallbackTextEditorHost(QWidget *parentWidget, QObject *parent = nullptr);
    ~FallbackTextEditorHost() override;

    QWidget *widget() override;
    QString backendName() const override;

    QString text() const override;
    void setText(const QString &content) override;

    bool openFile(const QString &filePath) override;
    bool save() override;
    bool saveAs(const QString &filePath) override;
    QString currentFilePath() const override;

    void setHighlightingMode(const QString &mode) override;

    bool supportsViMode() const override;
    bool viModeEnabled() const override;
    void setViModeEnabled(bool enabled) override;

    bool supportsNativeSettingsDialog() const override;
    void openNativeSettingsDialog(QWidget *parent) override;

    // Convenience helpers (also useful for automated testing)
    void openFindBar(bool withReplace = false);
    void closeFindBar();
    void openGoToLineDialog();
    void toggleLineComment();

private:
    void applyStoredConfig();
    void updateStatusBar();
    void updateFindHighlights();
    bool findMatch(bool forward);
    void replaceCurrentMatch();
    void replaceAllMatches();
    void executeViCommand(const QString &rawCommand);

    QWidget *m_container = nullptr;
    PortableCodeEditor *m_editor = nullptr;

    // Collapsible Find / Replace bar
    QWidget *m_findBar = nullptr;
    QWidget *m_replaceRow = nullptr;
    QLineEdit *m_findEdit = nullptr;
    QLineEdit *m_replaceEdit = nullptr;
    QLabel *m_matchCountLabel = nullptr;
    QToolButton *m_caseBtn = nullptr;
    QToolButton *m_regexBtn = nullptr;

    // Kate-style bottom status bar
    QWidget *m_statusBar = nullptr;
    QLabel *m_viBadge = nullptr;
    QLineEdit *m_viCmdEdit = nullptr;
    QLabel *m_statusMsgLabel = nullptr;
    QToolButton *m_cursorPosBtn = nullptr;
    QLabel *m_modeLabel = nullptr;
    QLabel *m_indentLabel = nullptr;

    QString m_currentFilePath;
    QString m_language = QStringLiteral("SPICE");
    QString m_lastSearchPattern;
    bool m_settingText = false;
};

} // namespace qucsse::integrations
