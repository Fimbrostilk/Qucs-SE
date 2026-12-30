#include "qucsse/plotting/calculation_engine.h"

#include "qucsse/plotting/si_formatter.h"

#include <QRegularExpression>

#include <algorithm>

namespace qucsse::plotting {

namespace {

QString formatTraceCell(const EvaluatedTrace &tr,
                        qsizetype idx,
                        core::ComplexFormat fmt,
                        const QString &unitOverride,
                        int precision) {
    if (!tr.valid) {
        return tr.error.isEmpty() ? QStringLiteral("--") : QStringLiteral("Err");
    }
    const QString unit = unitOverride.isEmpty() ? tr.yUnit : unitOverride;
    if (tr.isComplex && !tr.complexY.isEmpty()) {
        const qsizetype safeIdx = std::clamp<qsizetype>(idx, 0, tr.complexY.size() - 1);
        return SiFormatter::formatComplex(tr.complexY.at(safeIdx), fmt, unit, precision);
    }
    if (!tr.y.isEmpty()) {
        const qsizetype safeIdx = std::clamp<qsizetype>(idx, 0, tr.y.size() - 1);
        return SiFormatter::format(tr.y.at(safeIdx), unit, precision);
    }
    return QStringLiteral("--");
}

} // namespace

CalculationContext CalculationEngine::evaluateEquations(
    const simulation::SimulationDataset &dataset,
    const QList<core::CodeBlockInstance> &codeBlocks) {
    CalculationContext ctx;

    // Seed NGSpice .meas / print measurements first
    for (const auto &meas : dataset.measurements) {
        EvaluatedTrace tr;
        tr.valid = true;
        tr.isScalar = true;
        tr.x = {0.0};
        tr.isComplex = meas.isComplex;
        if (meas.isComplex) {
            tr.complexY = {meas.complexValue};
            tr.y = {std::abs(meas.complexValue)};
        } else {
            tr.y = {meas.realValue};
        }
        ctx.variablesByLowerName.insert(meas.name.toLower(), tr);
        const QString srcLabel = meas.source.trimmed().isEmpty()
                                     ? QStringLiteral("(sim)")
                                     : QStringLiteral("(%1)").arg(meas.source.trimmed());
        ctx.orderedVariables.push_back({meas.name, srcLabel, tr});
    }

    // Collect enabled Equations blocks sorted by order
    QList<const core::CodeBlockInstance *> eqBlocks;
    for (const auto &cb : codeBlocks) {
        if (cb.enabled && cb.isEquationsBlock()) {
            eqBlocks.push_back(&cb);
        }
    }
    std::stable_sort(eqBlocks.begin(), eqBlocks.end(),
                     [](const core::CodeBlockInstance *a, const core::CodeBlockInstance *b) {
                         return a->order < b->order;
                     });

    static const QRegularExpression assignRe(
        QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*(.+)$"));
    static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));

    for (const auto *cb : eqBlocks) {
        const QStringList lines = cb->code.split(lineSplitRe);
        for (const QString &rawLine : lines) {
            const QString trimmed = rawLine.trimmed();
            if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('*')) ||
                trimmed.startsWith(QLatin1Char('#')) || trimmed.startsWith(QStringLiteral("//"))) {
                continue;
            }
            const auto m = assignRe.match(trimmed);
            if (!m.hasMatch()) {
                continue;
            }
            const QString varName = m.captured(1).trimmed();
            const QString expr = m.captured(2).trimmed();
            EvaluatedTrace tr = ExpressionEngine::evaluateInDataset(
                dataset, QString(), expr, &ctx.variablesByLowerName);
            if (!tr.valid && !tr.error.isEmpty()) {
                ctx.errors << QStringLiteral("%1: %2").arg(varName, tr.error);
            }
            ctx.variablesByLowerName.insert(varName.toLower(), tr);
            // Update existing ordered entry or append
            bool updated = false;
            for (auto &ov : ctx.orderedVariables) {
                if (ov.name.compare(varName, Qt::CaseInsensitive) == 0) {
                    ov.expression = expr;
                    ov.trace = tr;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                ctx.orderedVariables.push_back({varName, expr, tr});
            }
        }
    }

    return ctx;
}

EvaluatedResultTable CalculationEngine::evaluateResultTable(
    const core::ResultTableInstance &table,
    const simulation::SimulationDataset &dataset,
    const CalculationContext &context,
    bool clampSweepRows) {
    EvaluatedResultTable out;

    // Build effective rows: explicit table.rows, or auto-populate from context variables
    QList<core::ResultTableRow> effectiveRows = table.rows;
    if (effectiveRows.isEmpty()) {
        for (const auto &ov : context.orderedVariables) {
            effectiveRows.push_back({ov.name, ov.name, ov.trace.yUnit, core::ComplexFormat::Auto});
        }
    }
    if (effectiveRows.isEmpty()) {
        out.columnHeaders = {QStringLiteral("Variable"), QStringLiteral("Value")};
        return out;
    }

    struct EvalRow {
        QString label;
        QString unit;
        core::ComplexFormat fmt;
        EvaluatedTrace trace;
    };
    QList<EvalRow> evaluated;
    evaluated.reserve(effectiveRows.size());

    bool anyMultiPoint = false;
    qsizetype sweepLen = 0;
    const EvaluatedTrace *sweepSource = nullptr;

    for (const auto &r : effectiveRows) {
        EvaluatedTrace tr = ExpressionEngine::evaluateInDataset(
            dataset, table.defaultAnalysis, r.expression, &context.variablesByLowerName);
        if (!tr.valid && !tr.error.isEmpty()) {
            out.errors << QStringLiteral("%1: %2")
                              .arg(r.label.isEmpty() ? r.expression : r.label, tr.error);
        }
        const core::ComplexFormat rowFmt =
            (r.complexFormat == core::ComplexFormat::Auto) ? table.complexFormat : r.complexFormat;
        const QString lbl = r.label.trimmed().isEmpty() ? r.expression.trimmed() : r.label.trimmed();
        evaluated.push_back({lbl, r.unit.trimmed(), rowFmt, std::move(tr)});

        const auto &lastTr = evaluated.last().trace;
        if (lastTr.valid && !lastTr.isScalar && lastTr.x.size() > 1) {
            anyMultiPoint = true;
            if (!sweepSource) {
                sweepSource = &lastTr;
                sweepLen = lastTr.x.size();
            }
        }
    }

    if (!anyMultiPoint) {
        // Clean compact Variable | Value table (ideal for single-point AC impedance, .op, .meas, rms)
        out.isSweepTable = false;
        out.columnHeaders = {QStringLiteral("Variable"), QStringLiteral("Value")};
        for (const auto &er : evaluated) {
            const QString valStr = er.trace.valid
                                       ? formatTraceCell(er.trace, 0, er.fmt, er.unit, table.precision)
                                       : (er.trace.error.isEmpty() ? QStringLiteral("--")
                                                                   : QStringLiteral("Error"));
            out.rows.push_back({er.label, valStr});
        }
        return out;
    }

    // Multi-point tabular view with X sweep column
    out.isSweepTable = true;
    out.xHeader = sweepSource && !sweepSource->xUnit.isEmpty()
                      ? QStringLiteral("X (%1)").arg(sweepSource->xUnit)
                      : QStringLiteral("X");
    out.columnHeaders.push_back(out.xHeader);
    for (const auto &er : evaluated) {
        out.columnHeaders.push_back(er.label);
    }

    const qsizetype maxRows =
        clampSweepRows ? std::min<qsizetype>(sweepLen, std::max(1, table.maxSweepRows)) : sweepLen;
    for (qsizetype r = 0; r < maxRows; ++r) {
        // Sample evenly across sweep if clamped and sweepLen > maxRows
        const qsizetype idx =
            (clampSweepRows && sweepLen > maxRows && maxRows > 1)
                ? static_cast<qsizetype>((r * (sweepLen - 1)) / (maxRows - 1))
                : r;
        QStringList cells;
        const QString xStr =
            SiFormatter::format(sweepSource->x.at(idx), sweepSource->xUnit, table.precision);
        out.xFormattedValues.push_back(xStr);
        cells.push_back(xStr);
        for (const auto &er : evaluated) {
            cells.push_back(formatTraceCell(er.trace, idx, er.fmt, er.unit, table.precision));
        }
        out.rows.push_back(std::move(cells));
    }
    return out;
}

QString CalculationEngine::toCsv(const EvaluatedResultTable &table) {
    QStringList lines;
    auto escapeCsv = [](const QString &s) {
        if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) ||
            s.contains(QLatin1Char('\n'))) {
            QString copy = s;
            copy.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QStringLiteral("\"%1\"").arg(copy);
        }
        return s;
    };
    QStringList hdr;
    for (const QString &h : table.columnHeaders) hdr << escapeCsv(h);
    lines << hdr.join(QLatin1Char(','));
    for (const auto &row : table.rows) {
        QStringList cells;
        for (const QString &c : row) cells << escapeCsv(c);
        lines << cells.join(QLatin1Char(','));
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString CalculationEngine::toLatexTabular(const EvaluatedResultTable &table,
                                          const QString &caption) {
    const int cols = static_cast<int>(table.columnHeaders.size());
    if (cols == 0) {
        return {};
    }
    auto escTex = [](const QString &s) {
        QString out;
        out.reserve(s.size() + 16);
        for (const QChar ch : s) {
            switch (ch.unicode()) {
            case '\\': out += QStringLiteral("\\textbackslash{}"); break;
            case '{':  out += QStringLiteral("\\{"); break;
            case '}':  out += QStringLiteral("\\}"); break;
            case '_':  out += QStringLiteral("\\_"); break;
            case '%':  out += QStringLiteral("\\%"); break;
            case '&':  out += QStringLiteral("\\&"); break;
            case '#':  out += QStringLiteral("\\#"); break;
            case '$':  out += QStringLiteral("\\$"); break;
            case '^':  out += QStringLiteral("\\textasciicircum{}"); break;
            case '~':  out += QStringLiteral("\\textasciitilde{}"); break;
            case 0x2220: out += QStringLiteral("$\\angle$"); break; // ∠
            case 0x00B0: out += QStringLiteral("$^\\circ$"); break; // °
            case 0x03A9: out += QStringLiteral("$\\Omega$"); break; // Ω
            default:   out += ch; break;
            }
        }
        return out;
    };
    QString colSpec = QStringLiteral("l");
    for (int i = 1; i < cols; ++i) colSpec += QStringLiteral("r");

    QStringList lines;
    lines << QStringLiteral("\\begin{table}[htbp]");
    lines << QStringLiteral("\\centering");
    if (!caption.trimmed().isEmpty()) {
        lines << QStringLiteral("\\caption{%1}").arg(escTex(caption));
    }
    lines << QStringLiteral("\\begin{tabular}{%1}").arg(colSpec);
    lines << QStringLiteral("\\hline");
    QStringList hdr;
    for (const QString &h : table.columnHeaders) hdr << QStringLiteral("\\textbf{%1}").arg(escTex(h));
    lines << hdr.join(QStringLiteral(" & ")) + QStringLiteral(" \\\\");
    lines << QStringLiteral("\\hline");
    for (const auto &row : table.rows) {
        QStringList cells;
        for (const QString &c : row) cells << escTex(c);
        lines << cells.join(QStringLiteral(" & ")) + QStringLiteral(" \\\\");
    }
    lines << QStringLiteral("\\hline");
    lines << QStringLiteral("\\end{tabular}");
    lines << QStringLiteral("\\end{table}");
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

} // namespace qucsse::plotting
