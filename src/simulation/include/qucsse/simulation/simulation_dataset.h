#pragma once

#include <QList>
#include <QString>
#include <QVector>

#include <complex>

namespace qucsse::simulation {

struct SimulationVector {
    QString name;
    QString type;
    bool isComplex = false;
    QVector<double> realValues;
    QVector<std::complex<double>> complexValues;

    qsizetype pointCount() const;
    double minMagnitude() const;
    double maxMagnitude() const;
};

struct SimulationPlot {
    QString title;
    QString date;
    QString plotName;
    QString flags;
    bool isComplex = false;
    QList<SimulationVector> vectors;

    const SimulationVector *findVector(const QString &name) const;
};

struct SimulationDataset {
    QList<SimulationPlot> plots;

    bool isEmpty() const { return plots.isEmpty(); }
};

struct SimulationRunResult {
    bool success = false;
    int exitCode = -1;
    QString netlistPath;
    QString rawFilePath;
    QString logOutput;
    QString errorMessage;
    SimulationDataset dataset;
};

} // namespace qucsse::simulation
