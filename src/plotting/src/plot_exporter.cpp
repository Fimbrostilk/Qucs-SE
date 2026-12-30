#include "qucsse/plotting/plot_exporter.h"

#include "qucsse/plotting/plot_renderer.h"

#include <QApplication>
#include <QFile>
#include <QImage>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QTextStream>

#ifdef QUCSSE_HAVE_QT_SVG
#include <QSvgGenerator>
#endif

#include <algorithm>

namespace qucsse::plotting {

namespace {

PlotFigureConfig prepareExportConfig(const PlotFigureConfig &config, bool forcePublicationLight) {
    PlotFigureConfig cfg = config;
    if (forcePublicationLight) {
        cfg.themePreset = ThemePreset::PublicationLight;
    }
    return cfg;
}

} // namespace

bool PlotExporter::exportPng(const QString &filePath,
                             const PlotFigureConfig &config,
                             const EvaluatedFigure &evaluated,
                             const QPalette &palette,
                             const QSize &size,
                             bool forcePublicationLight,
                             QString *errorMessage) {
    const QSize effectiveSize = size.isValid() ? size : QSize(1600, 1000);
    QImage img(effectiveSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter painter(&img);
    if (qApp) {
        painter.setFont(QApplication::font());
    }
    const PlotFigureConfig cfg = prepareExportConfig(config, forcePublicationLight);
    PlotRenderer::render(&painter, QRectF(QPointF(0.0, 0.0), QSizeF(effectiveSize)), cfg, evaluated,
                         palette);
    painter.end();

    if (!img.save(filePath, "PNG")) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to write PNG image to %1").arg(filePath);
        }
        return false;
    }
    return true;
}

bool PlotExporter::exportPdf(const QString &filePath,
                             const PlotFigureConfig &config,
                             const EvaluatedFigure &evaluated,
                             const QPalette &palette,
                             bool forcePublicationLight,
                             QString *errorMessage) {
    QPdfWriter writer(filePath);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setResolution(150);
    writer.setTitle(config.title);
    writer.setCreator(QStringLiteral("Qucs-SE"));

    QPainter painter(&writer);
    if (!painter.isActive()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to initialize PDF writer for %1").arg(filePath);
        }
        return false;
    }
    if (qApp) {
        painter.setFont(QApplication::font());
    }

    const PlotFigureConfig cfg = prepareExportConfig(config, forcePublicationLight);
    const QRectF pageRect(0.0, 0.0, writer.width(), writer.height());
    PlotRenderer::render(&painter, pageRect, cfg, evaluated, palette);
    painter.end();
    return true;
}

bool PlotExporter::exportSvg(const QString &filePath,
                             const PlotFigureConfig &config,
                             const EvaluatedFigure &evaluated,
                             const QPalette &palette,
                             const QSize &size,
                             bool forcePublicationLight,
                             QString *errorMessage) {
#ifdef QUCSSE_HAVE_QT_SVG
    const QSize effectiveSize = size.isValid() ? size : QSize(960, 600);
    QSvgGenerator generator;
    generator.setFileName(filePath);
    generator.setSize(effectiveSize);
    generator.setViewBox(QRect(QPoint(0, 0), effectiveSize));
    generator.setTitle(config.title);
    generator.setDescription(QStringLiteral("Exported by Qucs-SE"));

    QPainter painter(&generator);
    if (!painter.isActive()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to initialize SVG generator for %1").arg(filePath);
        }
        return false;
    }
    if (qApp) {
        painter.setFont(QApplication::font());
    }

    const PlotFigureConfig cfg = prepareExportConfig(config, forcePublicationLight);
    PlotRenderer::render(&painter, QRectF(QPointF(0.0, 0.0), QSizeF(effectiveSize)), cfg, evaluated,
                         palette);
    painter.end();
    return true;
#else
    Q_UNUSED(filePath)
    Q_UNUSED(config)
    Q_UNUSED(evaluated)
    Q_UNUSED(palette)
    Q_UNUSED(size)
    Q_UNUSED(forcePublicationLight)
    if (errorMessage) {
        *errorMessage = QStringLiteral("SVG export requires Qt6::Svg (not enabled in this build).");
    }
    return false;
#endif
}

bool PlotExporter::exportCsv(const QString &filePath,
                             const PlotFigureConfig &config,
                             const EvaluatedFigure &evaluated,
                             QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot open %1 for writing.").arg(filePath);
        }
        return false;
    }

    struct Column {
        QString header;
        const QVector<double> *values = nullptr;
    };

    QList<Column> columns;
    const QVector<double> *xVec = nullptr;
    qsizetype maxRows = 0;

    for (int p = 0; p < config.panes.size() && p < evaluated.panes.size(); ++p) {
        const auto &paneCfg = config.panes.at(p);
        const auto &paneEval = evaluated.panes.at(p);
        for (int t = 0; t < paneCfg.traces.size() && t < paneEval.traces.size(); ++t) {
            const auto &tr = paneEval.traces.at(t);
            if (!tr.valid || tr.x.isEmpty()) {
                continue;
            }
            if (!xVec) {
                xVec = &tr.x;
                const auto &effX = config.effectiveXAxis(p);
                const QString xHeader = effX.label.isEmpty() ? QStringLiteral("x") : effX.label;
                columns.push_back({xHeader, xVec});
            }
            columns.push_back({paneCfg.traces.at(t).displayLabel(), &tr.y});
            maxRows = std::max(maxRows, tr.y.size());
        }
    }

    QTextStream out(&file);
    QStringList headers;
    for (const auto &col : columns) {
        QString h = col.header;
        h.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        headers << QStringLiteral("\"%1\"").arg(h);
    }
    out << headers.join(QLatin1Char(',')) << QLatin1Char('\n');

    for (qsizetype r = 0; r < maxRows; ++r) {
        QStringList row;
        for (const auto &col : columns) {
            if (r < col.values->size()) {
                row << QString::number(col.values->at(r), 'g', 12);
            } else {
                row << QString();
            }
        }
        out << row.join(QLatin1Char(',')) << QLatin1Char('\n');
    }

    return true;
}

} // namespace qucsse::plotting
