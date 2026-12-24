#pragma once

#include <QPointer>
#include <QWidget>

class QAbstractScrollArea;

namespace qucsse::app {

class ScrollFadeOverlay : public QWidget {
    Q_OBJECT

public:
    static ScrollFadeOverlay *attach(QAbstractScrollArea *area, int fadeExtentPx = 22);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    explicit ScrollFadeOverlay(QAbstractScrollArea *area, int fadeExtentPx);
    void syncGeometryAndUpdate();

    QPointer<QAbstractScrollArea> m_area;
    int m_fadeExtent = 22;
};

} // namespace qucsse::app
