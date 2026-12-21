#include "qucsse/plotting/expression_engine.h"

#include "qucsse/plotting/si_formatter.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace qucsse::plotting {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct EvalValue {
    bool isComplex = false;
    QVector<double> realVals;
    QVector<std::complex<double>> complexVals;
    QString unit;
    bool isDecibel = false;
    bool isPhase = false;

    static EvalValue scalar(double v, qsizetype n) {
        EvalValue out;
        out.isComplex = false;
        out.realVals.fill(v, n);
        return out;
    }

    std::complex<double> atComplex(qsizetype i) const {
        if (isComplex) {
            return complexVals.at(i);
        }
        return std::complex<double>(realVals.at(i), 0.0);
    }

    double atReal(qsizetype i) const {
        if (isComplex) {
            return std::abs(complexVals.at(i));
        }
        return realVals.at(i);
    }
};

class Parser {
public:
    Parser(const simulation::SimulationPlot &plot, const QVector<double> &sweepX,
           const QString &expr)
        : m_plot(plot), m_sweepX(sweepX), m_expr(expr), m_n(sweepX.size()) {}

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
            EvalValue exp = parsePower(); // right-associative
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

        // Optional SI suffix (e.g., 1k, 100n, 1Meg, 10u, 5m)
        const qsizetype sufStart = m_pos;
        while (m_pos < m_expr.size() && m_expr.at(m_pos).isLetter()) {
            ++m_pos;
        }
        if (m_pos > sufStart) {
            const QString suf = m_expr.mid(sufStart, m_pos - sufStart);
            const QString low = suf.toLower();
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

    EvalValue lookupVector(const QString &name) {
        const auto *vec = m_plot.findVector(name);
        if (!vec) {
            return {};
        }
        EvalValue out;
        out.isComplex = vec->isComplex;
        out.realVals = vec->realValues;
        out.complexVals = vec->complexValues;
        out.unit = SiFormatter::inferUnitFromType(vec->type);
        return out;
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
        if (m_pos < m_expr.size() && m_expr.at(m_pos) == QLatin1Char('(')) {
            // Check direct SPICE vector references like v(out), v(in,out), i(v1), @r1[i]
            if (low == QStringLiteral("v") || low == QStringLiteral("i")) {
                const qsizetype closePos = m_expr.indexOf(QLatin1Char(')'), m_pos + 1);
                if (closePos > m_pos) {
                    const QString inside = m_expr.mid(m_pos + 1, closePos - m_pos - 1).trimmed();
                    const QString fullVecName = QStringLiteral("%1(%2)").arg(low, inside);
                    if (m_plot.findVector(fullVecName) != nullptr) {
                        m_pos = closePos + 1;
                        return lookupVector(fullVecName);
                    }
                    // Support differential voltage v(a,b) = v(a) - v(b)
                    if (low == QStringLiteral("v") && inside.contains(QLatin1Char(','))) {
                        const QStringList nodes = inside.split(QLatin1Char(','));
                        if (nodes.size() == 2) {
                            const QString vaName =
                                QStringLiteral("v(%1)").arg(nodes.at(0).trimmed());
                            const QString vbName =
                                QStringLiteral("v(%1)").arg(nodes.at(1).trimmed());
                            const bool hasA = (nodes.at(0).trimmed() == QStringLiteral("0") ||
                                               m_plot.findVector(vaName) != nullptr);
                            const bool hasB = (nodes.at(1).trimmed() == QStringLiteral("0") ||
                                               m_plot.findVector(vbName) != nullptr);
                            if (hasA && hasB) {
                                m_pos = closePos + 1;
                                EvalValue va = (nodes.at(0).trimmed() == QStringLiteral("0"))
                                                   ? EvalValue::scalar(0.0, m_n)
                                                   : lookupVector(vaName);
                                EvalValue vb = (nodes.at(1).trimmed() == QStringLiteral("0"))
                                                   ? EvalValue::scalar(0.0, m_n)
                                                   : lookupVector(vbName);
                                EvalValue diff = applyBinary(va, vb, QLatin1Char('-'));
                                diff.unit = QStringLiteral("V");
                                return diff;
                            }
                        }
                    }
                }
            }

            // Standard math function call
            ++m_pos; // consume '('
            EvalValue arg = parseAddSub();
            if (!matchChar(QLatin1Char(')'))) {
                if (m_error.isEmpty()) {
                    m_error = QStringLiteral("Expected ')' after function '%1'.").arg(ident);
                }
                return {};
            }
            if (!m_error.isEmpty()) {
                return {};
            }
            return applyFunction(low, arg);
        }

        // Constants or bare vector names
        if (low == QStringLiteral("pi")) {
            return EvalValue::scalar(kPi, m_n);
        }
        if (m_plot.findVector(ident) != nullptr) {
            return lookupVector(ident);
        }

        m_error = QStringLiteral("Unknown vector or identifier '%1'.").arg(ident);
        return {};
    }

    EvalValue applyBinary(const EvalValue &a, const EvalValue &b, QChar op) {
        EvalValue out;
        if (a.isComplex || b.isComplex) {
            out.isComplex = true;
            out.complexVals.resize(m_n);
            for (qsizetype i = 0; i < m_n; ++i) {
                const auto ca = a.atComplex(i);
                const auto cb = b.atComplex(i);
                switch (op.toLatin1()) {
                case '+':
                    out.complexVals[i] = ca + cb;
                    break;
                case '-':
                    out.complexVals[i] = ca - cb;
                    break;
                case '*':
                    out.complexVals[i] = ca * cb;
                    break;
                case '/':
                    out.complexVals[i] =
                        (std::abs(cb) > 1e-30) ? (ca / cb) : std::complex<double>(0.0, 0.0);
                    break;
                case '^':
                    out.complexVals[i] = std::pow(ca, cb);
                    break;
                default:
                    break;
                }
            }
        } else {
            out.isComplex = false;
            out.realVals.resize(m_n);
            for (qsizetype i = 0; i < m_n; ++i) {
                const double ra = a.atReal(i);
                const double rb = b.atReal(i);
                switch (op.toLatin1()) {
                case '+':
                    out.realVals[i] = ra + rb;
                    break;
                case '-':
                    out.realVals[i] = ra - rb;
                    break;
                case '*':
                    out.realVals[i] = ra * rb;
                    break;
                case '/':
                    out.realVals[i] = (std::abs(rb) > 1e-30) ? (ra / rb) : 0.0;
                    break;
                case '^':
                    out.realVals[i] = std::pow(ra, rb);
                    break;
                default:
                    break;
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

    EvalValue applyFunction(const QString &fn, const EvalValue &arg) {
        EvalValue out;
        out.isComplex = false;
        out.realVals.resize(m_n);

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
            fn == QStringLiteral("phase_wrap")) {
            const bool unwrap = (fn != QStringLiteral("phase_wrap"));
            double offsetDeg = 0.0;
            double prevRaw = 0.0;
            for (qsizetype i = 0; i < m_n; ++i) {
                const auto c = arg.atComplex(i);
                const double rawDeg = std::atan2(c.imag(), c.real()) * (180.0 / kPi);
                if (unwrap && i > 0) {
                    const double diff = rawDeg - prevRaw;
                    if (diff > 180.0) {
                        offsetDeg -= 360.0;
                    } else if (diff < -180.0) {
                        offsetDeg += 360.0;
                    }
                }
                prevRaw = rawDeg;
                out.realVals[i] = rawDeg + offsetDeg;
            }
            out.unit = QStringLiteral("°");
            out.isPhase = true;
            return out;
        }

        if (fn == QStringLiteral("re") || fn == QStringLiteral("real")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = arg.atComplex(i).real();
            }
            out.unit = arg.unit;
            return out;
        }

        if (fn == QStringLiteral("im") || fn == QStringLiteral("imag")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = arg.atComplex(i).imag();
            }
            out.unit = arg.unit;
            return out;
        }

        if (fn == QStringLiteral("sqrt")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::sqrt(std::max(0.0, arg.atReal(i)));
            }
            return out;
        }

        if (fn == QStringLiteral("log10")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::log10(std::max(1e-30, arg.atReal(i)));
            }
            return out;
        }

        if (fn == QStringLiteral("ln") || fn == QStringLiteral("log")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::log(std::max(1e-30, arg.atReal(i)));
            }
            return out;
        }

        if (fn == QStringLiteral("exp")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::exp(arg.atReal(i));
            }
            return out;
        }

        if (fn == QStringLiteral("sin")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::sin(arg.atReal(i));
            }
            return out;
        }

        if (fn == QStringLiteral("cos")) {
            for (qsizetype i = 0; i < m_n; ++i) {
                out.realVals[i] = std::cos(arg.atReal(i));
            }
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

    const simulation::SimulationPlot &m_plot;
    const QVector<double> &m_sweepX;
    QString m_expr;
    qsizetype m_pos = 0;
    qsizetype m_n = 0;
    QString m_error;
};

} // namespace

EvaluatedTrace ExpressionEngine::evaluate(const simulation::SimulationPlot &plot,
                                          const QString &yExpression,
                                          const QString &xExpression) {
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

    // Resolve X axis
    if (xExpression.trimmed().isEmpty()) {
        res.x = defaultX;
        res.xUnit = SiFormatter::inferUnitFromType(sweepVec.type);
    } else {
        Parser xParser(plot, defaultX, xExpression.trimmed());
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

    // Resolve Y axis
    const QString trimmedY = yExpression.trimmed();
    if (trimmedY.isEmpty()) {
        res.error = QStringLiteral("Empty Y expression.");
        return res;
    }

    Parser yParser(plot, res.x, trimmedY);
    EvalValue yVal;
    QString yErr;
    if (!yParser.parse(yVal, yErr)) {
        res.error = yErr;
        return res;
    }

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

} // namespace qucsse::plotting
