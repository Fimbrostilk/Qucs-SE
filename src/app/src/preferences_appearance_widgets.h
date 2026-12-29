#pragma once

#include "qucsse/schematic/schematic_appearance.h"

#include <QColor>
#include <QFont>
#include <QPalette>
#include <QWidget>

#include <functional>

class QPushButton;
class QToolButton;

namespace qucsse::app {

class ColorSwatchButton final : public QWidget {
    Q_OBJECT

public:
    explicit ColorSwatchButton(const QColor &fallbackColor, QWidget *parent = nullptr);

    void setOnChanged(std::function<void()> cb) { m_onChanged = std::move(cb); }

    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    void setFallbackColor(const QColor &c);

protected:
    void changeEvent(QEvent *event) override;

private:
    void refreshVisual();

    QColor m_color;
    QColor m_fallbackColor;
    QPushButton *m_pickBtn = nullptr;
    QToolButton *m_resetBtn = nullptr;
    std::function<void()> m_onChanged;
};

class AppearancePreviewWidget final : public QWidget {
    Q_OBJECT

public:
    explicit AppearancePreviewWidget(QWidget *parent = nullptr);

    void setPreviewState(const schematic::SchematicAppearance &app,
                         int gridStep,
                         const QPalette &themePalette,
                         const QFont &previewFont);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    schematic::SchematicAppearance m_app;
    int m_gridStep = 20;
    QPalette m_themePalette;
    QFont m_previewFont;
};

} // namespace qucsse::app
