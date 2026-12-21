#pragma once

#include <QWidget>

namespace qucsse::plotting {

class PlotWorkspace : public QWidget {
    Q_OBJECT

public:
    explicit PlotWorkspace(QWidget *parent = nullptr);
};

} // namespace qucsse::plotting
