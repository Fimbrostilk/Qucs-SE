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

struct SimulationMeasurement {
    QString name;
    bool isComplex = false;
    double realValue = 0.0;
    std::complex<double> complexValue{0.0, 0.0};
    QString source; // e.g. ".meas" or "print"
};

struct SimulationDataset {
    QList<SimulationPlot> plots;
    QList<SimulationMeasurement> measurements;

    bool isEmpty() const { return plots.isEmpty() && measurements.isEmpty(); }
    const SimulationMeasurement *findMeasurement(const QString &name) const;
    const SimulationPlot *findPlotByAlias(const QString &alias) const;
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
