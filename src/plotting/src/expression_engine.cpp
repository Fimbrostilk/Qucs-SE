#include "qucsse/plotting/expression_engine.h"

#include "qucsse/plotting/si_formatter.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <complex>

namespace qucsse::plotting {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct EvalValue {
    bool isComplex = false;
    bool isScalar = false;
    QVector<double> realVals;
    QVector<std::complex<double>> complexVals;
    QString unit;
    bool isDecibel = false;
    bool isPhase = false;

    static EvalValue scalar(double v, qsizetype n) {
        EvalValue out;
        out.isComplex = false;
        out.isScalar = true;
        out.realVals.fill(v, std::max<qsizetype>(1, n));
        return out;
    }

    static EvalValue complexScalar(std::complex<double> v, qsizetype n) {
        EvalValue out;
        out.isComplex = true;
        out.isScalar = true;
        out.complexVals.fill(v, std::max<qsizetype>(1, n));
        return out;
    }

    std::complex<double> atComplex(qsizetype i) const {
        if (isComplex) {
            return complexVals.at(std::min(i, complexVals.size() - 1));
        }
        return std::complex<double>(realVals.at(std::min(i, realVals.size() - 1)), 0.0);
    }

    double atReal(qsizetype i) const {
        if (isComplex) {
            return std::abs(complexVals.at(std::min(i, complexVals.size() - 1)));
        }
        return realVals.at(std::min(i, realVals.size() - 1));
    }
};

const simulation::SimulationPlot *resolveTargetPlotFromExpr(
    const simulation::SimulationDataset &dataset,
    const QString &defaultAnalysis,
    const QString &expr) {
    static const QRegularExpression prefixRe(
        QStringLiteral("\\b(ac|tran|dc|op)\\s*\\.\\s*(?:[A-Za-z_])"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = prefixRe.match(expr);
    if (m.hasMatch()) {
        if (const auto *p = dataset.findPlotByAlias(m.captured(1))) {
            return p;
        }
    }
    if (!defaultAnalysis.trimmed().isEmpty()) {
        if (const auto *p = dataset.findPlotByAlias(defaultAnalysis)) {
            return p;
        }
    }
    return dataset.plots.isEmpty() ? nullptr : &dataset.plots.first();
}

class Parser {
public:
    Parser(const simulation::SimulationPlot *plot,
           const QVector<double> &sweepX,
           const QString &expr,
           const simulation::SimulationDataset *dataset,
           const QMap<QString, EvaluatedTrace> *extraVars)
        : m_plot(plot), m_sweepX(sweepX), m_expr(expr), m_n(std::max<qsizetype>(1, sweepX.size())),
          m_dataset(dataset), m_extraVars(extraVars) {}

    bool parse(EvalValue &out, QString &error) {
        m_pos = 0;
        m_error.clear();
        out = parseAddSub();
        skipSpaces();
        if (m_error.isEmpty() && m_pos < m_expr.size()) {
            m_error = QStringLiteral("Unexpected token '%1' at position %2.")
                          .arg(m_expr.mid(m_pos), QString::number(m_pos));
        }
        error = m_error;
        return m_error.isEmpty();
    }

private:
    void skipSpaces() {
        while (m_pos < m_expr.size() && m_expr.at(m_pos).isSpace()) {
            ++m_pos;
        }
    }

    bool matchChar(QChar c) {
        skipSpaces();
        if (m_pos < m_expr.size() && m_expr.at(m_pos) == c) {
            ++m_pos;
            return true;
        }
        return false;
    }

    EvalValue parseAddSub() {
        EvalValue lhs = parseMulDiv();
        while (m_error.isEmpty()) {
            skipSpaces();
            if (m_pos >= m_expr.size()) {
                break;
            }
            const QChar op = m_expr.at(m_pos);
            if (op != QLatin1Char('+') && op != QLatin1Char('-')) {
                break;
            }
            ++m_pos;
            EvalValue rhs = parseMulDiv();
            if (!m_error.isEmpty()) {
                break;
            }
            lhs = applyBinary(lhs, rhs, op);
        }
        return lhs;
    }

    EvalValue parseMulDiv() {
        EvalValue lhs = parsePower();
        while (m_error.isEmpty()) {
            skipSpaces();
            if (m_pos >= m_expr.size()) {
                break;
            }
            const QChar op = m_expr.at(m_pos);
            if (op != QLatin1Char('*') && op != QLatin1Char('/')) {
                break;
            }
            ++m_pos;
            EvalValue rhs = parsePower();
            if (!m_error.isEmpty()) {
                break;
            }
            lhs = applyBinary(lhs, rhs, op);
        }
        return lhs;
    }

    EvalValue parsePower() {
        EvalValue base = parseUnary();
        skipSpaces();
        if (m_error.isEmpty() && m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('^')) {
            ++m_pos;
            EvalValue exp = parsePower();
            if (m_error.isEmpty()) {
                return applyBinary(base, exp, QLatin1Char('^'));
            }
        }
        return base;
    }

    EvalValue parseUnary() {
        skipSpaces();
        if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('+')) {
            ++m_pos;
            return parseUnary();
        }
        if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('-')) {
            ++m_pos;
            EvalValue val = parseUnary();
            if (!m_error.isEmpty()) {
                return {};
            }
            if (val.isComplex) {
                for (auto &c : val.complexVals) {
                    c = -c;
                }
            } else {
                for (double &r : val.realVals) {
                    r = -r;
                }
            }
            return val;
        }
        return parsePrimary();
    }

    EvalValue parsePrimary() {
        skipSpaces();
        if (m_pos >= m_expr.size()) {
            m_error = QStringLiteral("Unexpected end of expression.");
            return {};
        }

        const QChar ch = m_expr.at(m_pos);
        if (ch == QLatin1Char('(')) {
            ++m_pos;
            EvalValue val = parseAddSub();
            if (!matchChar(QLatin1Char(')'))) {
                if (m_error.isEmpty()) {
                    m_error = QStringLiteral("Expected closing ')'.");
                }
            }
            return val;
        }

        if (ch.isDigit() || ch == QLatin1Char('.')) {
            return parseNumber();
        }

        if (ch.isLetter() || ch == QLatin1Char('_')) {
            return parseIdentifierOrCall();
        }

        m_error = QStringLiteral("Unexpected character '%1'.").arg(ch);
        return {};
    }

    EvalValue parseNumber() {
        const qsizetype start = m_pos;
        while (m_pos < m_expr.size() &&
               (m_expr.at(m_pos).isDigit() || m_expr.at(m_pos) == QLatin1Char('.'))) {
            ++m_pos;
        }
        if (m_pos < m_expr.size() &&
            (m_expr.at(m_pos) == QLatin1Char('e') || m_expr.at(m_pos) == QLatin1Char('E'))) {
            ++m_pos;
            if (m_pos < m_expr.size() &&
                (m_expr.at(m_pos) == QLatin1Char('+') || m_expr.at(m_pos) == QLatin1Char('-'))) {
                ++m_pos;
            }
            while (m_pos < m_expr.size() && m_expr.at(m_pos).isDigit()) {
                ++m_pos;
            }
        }

        bool ok = false;
        double val = m_expr.mid(start, m_pos - start).toDouble(&ok);
        if (!ok) {
            m_error = QStringLiteral("Invalid number '%1'.").arg(m_expr.mid(start, m_pos - start));
            return {};
        }

        // Optional SI suffix (e.g., 1k, 100n, 1Meg, 10u, 5m) or imaginary 'j'
        const qsizetype sufStart = m_pos;
        while (m_pos < m_expr.size() && m_expr.at(m_pos).isLetter()) {
            ++m_pos;
        }
        if (m_pos > sufStart) {
            const QString suf = m_expr.mid(sufStart, m_pos - sufStart);
            const QString low = suf.toLower();
            if (low == QStringLiteral("j")) {
                return EvalValue::complexScalar({0.0, val}, m_n);
            }
            if (low == QStringLiteral("meg")) {
                val *= 1e6;
            } else if (suf == QStringLiteral("M")) {
                val *= 1e6;
            } else if (low == QStringLiteral("k")) {
                val *= 1e3;
            } else if (low == QStringLiteral("g")) {
                val *= 1e9;
            } else if (low == QStringLiteral("t")) {
                val *= 1e12;
            } else if (suf == QStringLiteral("m")) {
                val *= 1e-3;
            } else if (low == QStringLiteral("u")) {
                val *= 1e-6;
            } else if (low == QStringLiteral("n")) {
                val *= 1e-9;
            } else if (low == QStringLiteral("p")) {
                val *= 1e-12;
            } else if (low == QStringLiteral("f")) {
                val *= 1e-15;
            } else {
                m_pos = sufStart;
            }
        }

        return EvalValue::scalar(val, m_n);
    }

    EvalValue vectorToEvalValue(const simulation::SimulationVector &vec) const {
        EvalValue out;
        out.isComplex = vec.isComplex;
        out.isScalar = (vec.pointCount() == 1);
        out.unit = SiFormatter::inferUnitFromType(vec.type);

        if (vec.pointCount() == m_n) {
            out.realVals = vec.realValues;
            out.complexVals = vec.complexValues;
        } else if (vec.pointCount() == 1) {
            if (vec.isComplex) {
                out.complexVals.fill(vec.complexValues.first(), m_n);
            } else {
                out.realVals.fill(vec.realValues.first(), m_n);
            }
        } else if (vec.pointCount() > 0) {
            // Broadcast/clamp if referencing another plot of different length
            if (vec.isComplex) {
                out.complexVals.resize(m_n);
                for (qsizetype i = 0; i < m_n; ++i) {
                    out.complexVals[i] = vec.complexValues.at(std::min(i, vec.complexValues.size() - 1));
                }
            } else {
                out.realVals.resize(m_n);
                for (qsizetype i = 0; i < m_n; ++i) {
                    out.realVals[i] = vec.realValues.at(std::min(i, vec.realValues.size() - 1));
                }
            }
        }
        return out;
    }

    EvalValue lookupVectorInPlot(const simulation::SimulationPlot *plot, const QString &name) {
        if (!plot) {
            return {};
        }
        const auto *vec = plot->findVector(name);
        if (!vec) {
            return {};
        }
        return vectorToEvalValue(*vec);
    }

    EvalValue parseVectorRefInPlot(const simulation::SimulationPlot *targetPlot,
                                   const QString &ident) {
        const QString low = ident.toLower();
        skipSpaces();
        if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('(') &&
            (low == QStringLiteral("v") || low == QStringLiteral("i"))) {
            const qsizetype closePos = m_expr.indexOf(QLatin1Char(')'), m_pos + 1);
            if (closePos > m_pos) {
                const QString inside = m_expr.mid(m_pos + 1, closePos - m_pos - 1).trimmed();
                const QString fullVecName = QStringLiteral("%1(%2)").arg(low, inside);
                if (targetPlot && targetPlot->findVector(fullVecName) != nullptr) {
                    m_pos = closePos + 1;
                    return lookupVectorInPlot(targetPlot, fullVecName);
                }
                if (low == QStringLiteral("v") && inside.contains(QLatin1Char(',')) && targetPlot) {
                    const QStringList nodes = inside.split(QLatin1Char(','));
                    if (nodes.size() == 2) {
                        const QString vaName = QStringLiteral("v(%1)").arg(nodes.at(0).trimmed());
                        const QString vbName = QStringLiteral("v(%1)").arg(nodes.at(1).trimmed());
                        const bool hasA = (nodes.at(0).trimmed() == QStringLiteral("0") ||
                                           targetPlot->findVector(vaName) != nullptr);
                        const bool hasB = (nodes.at(1).trimmed() == QStringLiteral("0") ||
                                           targetPlot->findVector(vbName) != nullptr);
                        if (hasA && hasB) {
                            m_pos = closePos + 1;
                            EvalValue va = (nodes.at(0).trimmed() == QStringLiteral("0"))
                                               ? EvalValue::scalar(0.0, m_n)
                                               : lookupVectorInPlot(targetPlot, vaName);
                            EvalValue vb = (nodes.at(1).trimmed() == QStringLiteral("0"))
                                               ? EvalValue::scalar(0.0, m_n)
                                               : lookupVectorInPlot(targetPlot, vbName);
                            EvalValue diff = applyBinary(va, vb, QLatin1Char('-'));
                            diff.unit = QStringLiteral("V");
                            return diff;
                        }
                    }
                }
            }
        }
        if (targetPlot && targetPlot->findVector(ident) != nullptr) {
            return lookupVectorInPlot(targetPlot, ident);
        }
        m_error = QStringLiteral("Vector '%1' not found in requested analysis.").arg(ident);
        return {};
    }

    EvalValue parseIdentifierOrCall() {
        const qsizetype start = m_pos;
        while (m_pos < m_expr.size() &&
               (m_expr.at(m_pos).isLetterOrNumber() || m_expr.at(m_pos) == QLatin1Char('_'))) {
            ++m_pos;
        }
        const QString ident = m_expr.mid(start, m_pos - start);
        const QString low = ident.toLower();

        skipSpaces();
        // Support analysis prefix syntax: ac.v(ch1), tran.v(ch2), dc.i(v1), op.v(out)
        if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('.') && m_dataset) {
            if (const auto *prefPlot = m_dataset->findPlotByAlias(low)) {
                ++m_pos; // consume '.'
                skipSpaces();
                const qsizetype vStart = m_pos;
                while (m_pos < m_expr.size() &&
                       (m_expr.at(m_pos).isLetterOrNumber() || m_expr.at(m_pos) == QLatin1Char('_'))) {
                    ++m_pos;
                }
                const QString subIdent = m_expr.mid(vStart, m_pos - vStart);
                return parseVectorRefInPlot(prefPlot, subIdent);
            }
        }

        if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('(')) {
            // Check direct SPICE vector references like v(out), v(in,out), i(v1)
            if (low == QStringLiteral("v") || low == QStringLiteral("i")) {
                const qsizetype savedPos = m_pos;
                const QString savedErr = m_error;
                EvalValue vref = parseVectorRefInPlot(m_plot, ident);
                if (m_error.isEmpty()) {
                    return vref;
                }
                m_pos = savedPos;
                m_error = savedErr;
            }

            // Function call (1 or 2 arguments)
            ++m_pos; // consume '('
            EvalValue arg1 = parseAddSub();
            if (!m_error.isEmpty()) {
                return {};
            }
            skipSpaces();
            bool hasArg2 = false;
            EvalValue arg2;
            if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char(',')) {
                ++m_pos;
                arg2 = parseAddSub();
                hasArg2 = true;
                if (!m_error.isEmpty()) {
                    return {};
                }
            }
            if (!matchChar(QLatin1Char(')'))) {
                if (m_error.isEmpty()) {
                    m_error = QStringLiteral("Expected ')' after function '%1'.").arg(ident);
                }
                return {};
            }
            return hasArg2 ? applyBinaryFunction(low, arg1, arg2) : applyFunction(low, arg1);
        }

        // Constants
        if (low == QStringLiteral("pi")) {
            return EvalValue::scalar(kPi, m_n);
        }
        if (low == QStringLiteral("j")) {
            return EvalValue::complexScalar({0.0, 1.0}, m_n);
        }

        // Extra variables (from Equations blocks)
        if (m_extraVars) {
            const auto it = m_extraVars->constFind(low);
            if (it != m_extraVars->constEnd() && it->valid) {
                EvalValue out;
                out.isComplex = it->isComplex;
                out.isScalar = it->isScalar || (it->y.size() == 1);
                out.unit = it->yUnit;
                out.isDecibel = it->isDecibel;
                out.isPhase = it->isPhase;
                if (it->isComplex) {
                    if (it->complexY.size() == m_n) {
                        out.complexVals = it->complexY;
                    } else if (!it->complexY.isEmpty()) {
                        out.complexVals.resize(m_n);
                        for (qsizetype i = 0; i < m_n; ++i) {
                            out.complexVals[i] =
                                it->complexY.at(std::min(i, it->complexY.size() - 1));
                        }
                    }
                } else {
                    if (it->y.size() == m_n) {
                        out.realVals = it->y;
                    } else if (!it->y.isEmpty()) {
                        out.realVals.resize(m_n);
                        for (qsizetype i = 0; i < m_n; ++i) {
                            out.realVals[i] = it->y.at(std::min(i, it->y.size() - 1));
                        }
                    }
                }
                return out;
            }
        }

        // Bare vector names in active plot
        if (m_plot && m_plot->findVector(ident) != nullptr) {
            return lookupVectorInPlot(m_plot, ident);
        }

        // NGSpice .meas / print scalar measurements
        if (m_dataset) {
            if (const auto *meas = m_dataset->findMeasurement(ident)) {
                return meas->isComplex ? EvalValue::complexScalar(meas->complexValue, m_n)
                                       : EvalValue::scalar(meas->realValue, m_n);
            }
        }

        m_error = QStringLiteral("Unknown vector or identifier '%1'.").arg(ident);
        return {};
    }

    EvalValue applyBinary(const EvalValue &a, const EvalValue &b, QChar op) {
        EvalValue out;
        out.isScalar = a.isScalar && b.isScalar;
        if (a.isComplex || b.isComplex) {
            out.isComplex = true;
            out.complexVals.resize(m_n);
            for (qsizetype i = 0; i < m_n; ++i) {
                const auto ca = a.atComplex(i);
                const auto cb = b.atComplex(i);
                switch (op.toLatin1()) {
                case '+': out.complexVals[i] = ca + cb; break;
                case '-': out.complexVals[i] = ca - cb; break;
                case '*': out.complexVals[i] = ca * cb; break;
                case '/':
                    out.complexVals[i] =
                        (std::abs(cb) > 1e-30) ? (ca / cb) : std::complex<double>(0.0, 0.0);
                    break;
                case '^': out.complexVals[i] = std::pow(ca, cb); break;
                default: break;
                }
            }
        } else {
            out.isComplex = false;
            out.realVals.resize(m_n);
            for (qsizetype i = 0; i < m_n; ++i) {
                const double ra = a.atReal(i);
                const double rb = b.atReal(i);
                switch (op.toLatin1()) {
                case '+': out.realVals[i] = ra + rb; break;
                case '-': out.realVals[i] = ra - rb; break;
                case '*': out.realVals[i] = ra * rb; break;
                case '/': out.realVals[i] = (std::abs(rb) > 1e-30) ? (ra / rb) : 0.0; break;
                case '^': out.realVals[i] = std::pow(ra, rb); break;
                default: break;
                }
            }
        }

        if ((op == QLatin1Char('+') || op == QLatin1Char('-')) && a.unit == b.unit) {
            out.unit = a.unit;
        } else if (op == QLatin1Char('*') &&
                   ((a.unit == QStringLiteral("V") && b.unit == QStringLiteral("A")) ||
                    (a.unit == QStringLiteral("A") && b.unit == QStringLiteral("V")))) {
            out.unit = QStringLiteral("W");
        } else if (op == QLatin1Char('/') && a.unit == QStringLiteral("V") &&
                   b.unit == QStringLiteral("A")) {
            out.unit = QStringLiteral("Ω");
        }
        return out;
    }

    EvalValue applyBinaryFunction(const QString &fn, const EvalValue &arg1, const EvalValue &arg2) {
        if (fn == QStringLiteral("at") && !m_sweepX.isEmpty()) {
            const double targetX = arg2.atReal(0);
            // Find nearest / linearly interpolated value at targetX
            qsizetype bestIdx = 0;
            double bestDist = std::abs(m_sweepX.at(0) - targetX);
            for (qsizetype i = 1; i < m_sweepX.size(); ++i) {
                const double d = std::abs(m_sweepX.at(i) - targetX);
                if (d < bestDist) {
                    bestDist = d;
                    bestIdx = i;
                }
            }
            if (arg1.isComplex) {
                EvalValue out = EvalValue::complexScalar(arg1.atComplex(bestIdx), m_n);
                out.unit = arg1.unit;
                return out;
            }
            EvalValue out = EvalValue::scalar(arg1.atReal(bestIdx), m_n);
            out.unit = arg1.unit;
            return out;
        }
        m_error = QStringLiteral("Unknown 2-argument function '%1'.").arg(fn);
        return {};
    }

    EvalValue applyFunction(const QString &fn, const EvalValue &arg) {
        EvalValue out;
        out.isComplex = false;
        out.isScalar = arg.isScalar;
        out.realVals.resize(m_n);

        if (fn == QStringLiteral("conj")) {
            out.isComplex = true;
            out.complexVals.resize(m_n);
            for (qsizetype i = 0; i < m_n; ++i) {
                out.complexVals[i] = std::conj(arg.atComplex(i));
            }
            out.unit = arg.unit;
            return out;
        }

        // Scalar reductions across sweep
        if (fn == QStringLiteral("min") || fn == QStringLiteral("max") ||
            fn == QStringLiteral("vpp") || fn == QStringLiteral("pp") ||
            fn == QStringLiteral("mean") || fn == QStringLiteral("avg") ||
            fn == QStringLiteral("rms")) {
            double minV = arg.atReal(0);
            double maxV = minV;
            double sum = 0.0;
            double sumSq = 0.0;
            for (qsizetype i = 0; i < m_n; ++i) {
                const double v = arg.atReal(i);
                minV = std::min(minV, v);
                maxV = std::max(maxV, v);
                sum += v;
                sumSq += v * v;
            }
            double res = 0.0;
            if (fn == QStringLiteral("min")) res = minV;
            else if (fn == QStringLiteral("max")) res = maxV;
            else if (fn == QStringLiteral("vpp") || fn == QStringLiteral("pp")) res = maxV - minV;
            else if (fn == QStringLiteral("mean") || fn == QStringLiteral("avg"))
                res = sum / static_cast<double>(m_n);
            else if (fn == QStringLiteral("rms")) {
                if (m_sweepX.size() == m_n && m_n >= 2 &&
                    std::abs(m_sweepX.last() - m_sweepX.first()) > 1e-30) {
                    double integSq = 0.0;
                    for (qsizetype i = 1; i < m_n; ++i) {
                        const double dx = m_sweepX.at(i) - m_sweepX.at(i - 1);
                        const double v0 = arg.atReal(i - 1);
                        const double v1 = arg.atReal(i);
                        integSq += 0.5 * (v0 * v0 + v1 * v1) * dx;
                    }
                    res = std::sqrt(std::max(0.0, integSq / (m_sweepX.last() - m_sweepX.first())));
                } else {
                    res = std::sqrt(sumSq / static_cast<double>(m_n));
                }
            }
            EvalValue s = EvalValue::scalar(res, m_n);
            s.unit = arg.unit;
            return s;
        }

        if (fn == QStringLiteral("db")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                const double mag = std::max(std::abs(arg.atComplex(i)), 1e-30);
                out.realVals[i] = 20.0 * std::log10(mag);
            }
            out.unit = QStringLiteral("dB");
            out.isDecibel = true;
            return out;
        }

        if (fn == QStringLiteral("mag") || fn == QStringLiteral("abs")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::abs(arg.atComplex(i));
            }
            out.unit = arg.unit;
            return out;
        }

        if (fn == QStringLiteral("phase") || fn == QStringLiteral("ph") ||
            fn == QStringLiteral("angle") || fn == QStringLiteral("arg") ||
            fn == QStringLiteral("phase_wrap")) {
            const bool unwrap = (fn != QStringLiteral("phase_wrap") && m_n > 1);
            double offsetDeg = 0.0;
            double prevRaw = 0.0;
            for (qsizetype i = 0; i < m_n; ++i) {
                const auto c = arg.atComplex(i);
                const double rawDeg = std::atan2(c.imag(), c.real()) * (180.0 / kPi);
                if (unwrap && i > 0) {
                    const double diff = rawDeg - prevRaw;
                    if (diff > 180.0) offsetDeg -= 360.0;
                    else if (diff < -180.0) offsetDeg += 360.0;
                }
                prevRaw = rawDeg;
                out.realVals[i] = rawDeg + offsetDeg;
            }
            out.unit = QStringLiteral("°");
            out.isPhase = true;
            return out;
        }

        if (fn == QStringLiteral("re") || fn == QStringLiteral("real")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = arg.atComplex(i).real();
            out.unit = arg.unit;
            return out;
        }

        if (fn == QStringLiteral("im") || fn == QStringLiteral("imag")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = arg.atComplex(i).imag();
            out.unit = arg.unit;
            return out;
        }

        if (fn == QStringLiteral("sqrt")) {
            if (arg.isComplex) {
                out.isComplex = true;
                out.complexVals.resize(m_n);
                for (qsizetype i = 0; i < m_n; ++i) out.complexVals[i] = std::sqrt(arg.atComplex(i));
                return out;
            }
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = std::sqrt(std::max(0.0, arg.atReal(i)));
            return out;
        }

        if (fn == QStringLiteral("log10")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = std::log10(std::max(1e-30, arg.atReal(i)));
            return out;
        }

        if (fn == QStringLiteral("ln") || fn == QStringLiteral("log")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = std::log(std::max(1e-30, arg.atReal(i)));
            return out;
        }

        if (fn == QStringLiteral("exp")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = std::exp(arg.atReal(i));
            return out;
        }

        if (fn == QStringLiteral("sin")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = std::sin(arg.atReal(i));
            return out;
        }

        if (fn == QStringLiteral("cos")) {
            for (qsizetype i = 0; i < m_n; ++i) out.realVals[i] = std::cos(arg.atReal(i));
            return out;
        }

        if (fn == QStringLiteral("deriv") || fn == QStringLiteral("d")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                if (m_n < 2) {
                    out.realVals[i] = 0.0;
                } else if (i == 0) {
                    const double dx = m_sweepX.at(1) - m_sweepX.at(0);
                    out.realVals[i] =
                        (std::abs(dx) > 1e-30) ? ((arg.atReal(1) - arg.atReal(0)) / dx) : 0.0;
                } else if (i == m_n - 1) {
                    const double dx = m_sweepX.at(m_n - 1) - m_sweepX.at(m_n - 2);
                    out.realVals[i] =
                        (std::abs(dx) > 1e-30)
                            ? ((arg.atReal(m_n - 1) - arg.atReal(m_n - 2)) / dx)
                            : 0.0;
                } else {
                    const double dx = m_sweepX.at(i + 1) - m_sweepX.at(i - 1);
                    out.realVals[i] =
                        (std::abs(dx) > 1e-30)
                            ? ((arg.atReal(i + 1) - arg.atReal(i - 1)) / dx)
                            : 0.0;
                }
            }
            return out;
        }

        if (fn == QStringLiteral("integ") || fn == QStringLiteral("int")) {
            double acc = 0.0;
            for (qsizetype i = 0; i < m_n; ++i) {
                if (i > 0) {
                    const double dx = m_sweepX.at(i) - m_sweepX.at(i - 1);
                    acc += 0.5 * (arg.atReal(i) + arg.atReal(i - 1)) * dx;
                }
                out.realVals[i] = acc;
            }
            return out;
        }

        m_error = QStringLiteral("Unknown function '%1'.").arg(fn);
        return {};
    }

    const simulation::SimulationPlot *m_plot = nullptr;
    const QVector<double> &m_sweepX;
    QString m_expr;
    qsizetype m_pos = 0;
    qsizetype m_n = 1;
    const simulation::SimulationDataset *m_dataset = nullptr;
    const QMap<QString, EvaluatedTrace> *m_extraVars = nullptr;
    QString m_error;
};

} // namespace

EvaluatedTrace ExpressionEngine::evaluate(const simulation::SimulationPlot &plot,
                                          const QString &yExpression,
                                          const QString &xExpression,
                                          const simulation::SimulationDataset *dataset,
                                          const QMap<QString, EvaluatedTrace> *extraVars) {
    EvaluatedTrace res;
    if (plot.vectors.isEmpty()) {
        res.error = QStringLiteral("Simulation plot contains no vectors.");
        return res;
    }

    const auto &sweepVec = plot.vectors.first();
    const qsizetype n = sweepVec.pointCount();
    if (n == 0) {
        res.error = QStringLiteral("Simulation plot contains 0 points.");
        return res;
    }

    QVector<double> defaultX(n);
    for (qsizetype i = 0; i < n; ++i) {
        defaultX[i] = sweepVec.isComplex ? sweepVec.complexValues.at(i).real()
                                         : sweepVec.realValues.at(i);
    }

    if (xExpression.trimmed().isEmpty()) {
        res.x = defaultX;
        res.xUnit = SiFormatter::inferUnitFromType(sweepVec.type);
    } else {
        Parser xParser(&plot, defaultX, xExpression.trimmed(), dataset, extraVars);
        EvalValue xVal;
        QString xErr;
        if (!xParser.parse(xVal, xErr)) {
            res.error = QStringLiteral("X expression error: %1").arg(xErr);
            return res;
        }
        res.x.resize(n);
        for (qsizetype i = 0; i < n; ++i) {
            res.x[i] = xVal.isComplex ? xVal.complexVals.at(i).real() : xVal.realVals.at(i);
        }
        res.xUnit = xVal.unit;
    }

    const QString trimmedY = yExpression.trimmed();
    if (trimmedY.isEmpty()) {
        res.error = QStringLiteral("Empty Y expression.");
        return res;
    }

    Parser yParser(&plot, res.x, trimmedY, dataset, extraVars);
    EvalValue yVal;
    QString yErr;
    if (!yParser.parse(yVal, yErr)) {
        res.error = yErr;
        return res;
    }

    res.isScalar = yVal.isScalar || (n == 1);
    res.y.resize(n);
    res.isComplex = yVal.isComplex;
    if (yVal.isComplex) {
        res.complexY = yVal.complexVals;
    }
    for (qsizetype i = 0; i < n; ++i) {
        res.y[i] = yVal.atReal(i);
    }
    res.yUnit = yVal.unit;
    res.isDecibel = yVal.isDecibel;
    res.isPhase = yVal.isPhase;
    res.valid = true;
    return res;
}

EvaluatedTrace ExpressionEngine::evaluateInDataset(const simulation::SimulationDataset &dataset,
                                                   const QString &defaultAnalysis,
                                                   const QString &yExpression,
                                                   const QMap<QString, EvaluatedTrace> *extraVars,
                                                   const QString &xExpression) {
    const auto *plot = resolveTargetPlotFromExpr(dataset, defaultAnalysis, yExpression);
    if (plot && !plot->vectors.isEmpty()) {
        return evaluate(*plot, yExpression, xExpression, &dataset, extraVars);
    }

    // Scalar-only evaluation (e.g. .meas results or pure constants when no .raw plots exist)
    EvaluatedTrace res;
    const QString trimmedY = yExpression.trimmed();
    if (trimmedY.isEmpty()) {
        res.error = QStringLiteral("Empty expression.");
        return res;
    }
    const QVector<double> dummyX{0.0};
    Parser parser(nullptr, dummyX, trimmedY, &dataset, extraVars);
    EvalValue yVal;
    QString err;
    if (!parser.parse(yVal, err)) {
        res.error = err;
        return res;
    }
    res.valid = true;
    res.isScalar = true;
    res.x = {0.0};
    res.isComplex = yVal.isComplex;
    if (yVal.isComplex) {
        res.complexY = {yVal.atComplex(0)};
    }
    res.y = {yVal.atReal(0)};
    res.yUnit = yVal.unit;
    res.isDecibel = yVal.isDecibel;
    res.isPhase = yVal.isPhase;
    return res;
}

} // namespace qucsse::plotting
