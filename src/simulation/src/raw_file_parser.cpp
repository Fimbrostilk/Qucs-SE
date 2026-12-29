#include "qucsse/simulation/raw_file_parser.h"

#include <QFile>
#include <QStringList>
#include <QtEndian>

#include <cstring>

namespace qucsse::simulation {

namespace {

bool readLine(const QByteArray &data, qsizetype &offset, QByteArray &outLine) {
    if (offset >= data.size()) {
        return false;
    }
    const qsizetype nl = data.indexOf('\n', offset);
    if (nl < 0) {
        outLine = data.mid(offset);
        offset = data.size();
    } else {
        outLine = data.mid(offset, nl - offset);
        offset = nl + 1;
    }
    if (!outLine.isEmpty() && outLine.endsWith('\r')) {
        outLine.chop(1);
    }
    return true;
}

double readLittleEndianDouble(const char *ptr) {
    quint64 raw = 0;
    std::memcpy(&raw, ptr, sizeof(quint64));
    raw = qFromLittleEndian(raw);
    double val = 0.0;
    std::memcpy(&val, &raw, sizeof(double));
    return val;
}

bool parseValueToken(const QString &token,
                     bool isComplex,
                     double &outReal,
                     std::complex<double> &outComplex) {
    if (isComplex) {
        const QStringList parts = token.split(QLatin1Char(','));
        if (parts.size() != 2) {
            return false;
        }
        bool okRe = false;
        bool okIm = false;
        const double re = parts.at(0).trimmed().toDouble(&okRe);
        const double im = parts.at(1).trimmed().toDouble(&okIm);
        if (!okRe || !okIm) {
            return false;
        }
        outComplex = std::complex<double>(re, im);
        return true;
    }
    bool ok = false;
    outReal = token.trimmed().toDouble(&ok);
    return ok;
}

} // namespace

std::optional<SimulationDataset> RawFileParser::parseBytes(const QByteArray &data,
                                                           QString *errorMessage) {
    SimulationDataset dataset;
    qsizetype offset = 0;

    while (offset < data.size()) {
        // Skip leading blank lines between plots.
        QByteArray rawLine;
        while (offset < data.size()) {
            const qsizetype peek = offset;
            if (!readLine(data, offset, rawLine)) {
                break;
            }
            if (!rawLine.trimmed().isEmpty()) {
                offset = peek;
                break;
            }
        }
        if (offset >= data.size()) {
            break;
        }

        SimulationPlot plot;
        int numVariables = 0;
        int numPoints = 0;
        bool inVariablesSection = false;
        bool isBinary = false;
        bool isAscii = false;

        while (readLine(data, offset, rawLine)) {
            const QString line = QString::fromUtf8(rawLine);
            const QString trimmed = line.trimmed();

            if (trimmed.compare(QStringLiteral("Binary:"), Qt::CaseInsensitive) == 0) {
                isBinary = true;
                break;
            }
            if (trimmed.compare(QStringLiteral("Values:"), Qt::CaseInsensitive) == 0) {
                isAscii = true;
                break;
            }

            if (inVariablesSection) {
                if (trimmed.isEmpty()) {
                    continue;
                }
                // Check if another header keyword started (defensive).
                if (trimmed.contains(QLatin1Char(':')) && !trimmed.at(0).isDigit()) {
                    inVariablesSection = false;
                } else {
                    const QStringList cols = trimmed.simplified().split(QLatin1Char(' '));
                    if (cols.size() >= 3) {
                        SimulationVector vec;
                        vec.name = cols.at(1);
                        vec.type = cols.at(2);
                        plot.vectors.push_back(std::move(vec));
                    }
                    continue;
                }
            }

            if (line.startsWith(QStringLiteral("Title:"), Qt::CaseInsensitive)) {
                plot.title = line.mid(6).trimmed();
            } else if (line.startsWith(QStringLiteral("Date:"), Qt::CaseInsensitive)) {
                plot.date = line.mid(5).trimmed();
            } else if (line.startsWith(QStringLiteral("Plotname:"), Qt::CaseInsensitive)) {
                plot.plotName = line.mid(9).trimmed();
            } else if (line.startsWith(QStringLiteral("Flags:"), Qt::CaseInsensitive)) {
                plot.flags = line.mid(6).trimmed();
                plot.isComplex = plot.flags.contains(QStringLiteral("complex"), Qt::CaseInsensitive);
            } else if (line.startsWith(QStringLiteral("No. Variables:"), Qt::CaseInsensitive)) {
                numVariables = line.mid(14).trimmed().toInt();
            } else if (line.startsWith(QStringLiteral("No. Points:"), Qt::CaseInsensitive)) {
                numPoints = line.mid(11).trimmed().toInt();
            } else if (trimmed.compare(QStringLiteral("Variables:"), Qt::CaseInsensitive) == 0) {
                inVariablesSection = true;
            }
        }

        if (!isBinary && !isAscii) {
            if (dataset.plots.isEmpty()) {
                if (errorMessage) {
                    *errorMessage = QStringLiteral("Missing 'Binary:' or 'Values:' section in .raw file.");
                }
                return std::nullopt;
            }
            break;
        }

        if (numVariables <= 0 || plot.vectors.size() != numVariables || numPoints < 0) {
            if (errorMessage) {
                *errorMessage = QStringLiteral(
                    "Malformed .raw header: expected %1 variables (parsed %2), %3 points.")
                                    .arg(numVariables)
                                    .arg(plot.vectors.size())
                                    .arg(numPoints);
            }
            return std::nullopt;
        }

        for (auto &vec : plot.vectors) {
            vec.isComplex = plot.isComplex;
            if (plot.isComplex) {
                vec.complexValues.reserve(numPoints);
            } else {
                vec.realValues.reserve(numPoints);
            }
        }

        if (isBinary) {
            const qsizetype bytesPerEntry = plot.isComplex ? 16 : 8;
            const qsizetype requiredBytes =
                static_cast<qsizetype>(numPoints) * numVariables * bytesPerEntry;
            if (offset + requiredBytes > data.size()) {
                if (errorMessage) {
                    *errorMessage = QStringLiteral(
                        "Truncated binary .raw data: expected %1 bytes, only %2 available.")
                                        .arg(requiredBytes)
                                        .arg(data.size() - offset);
                }
                return std::nullopt;
            }

            const char *basePtr = data.constData() + offset;
            qsizetype cursor = 0;
            for (int p = 0; p < numPoints; ++p) {
                for (int v = 0; v < numVariables; ++v) {
                    if (plot.isComplex) {
                        const double re = readLittleEndianDouble(basePtr + cursor);
                        const double im = readLittleEndianDouble(basePtr + cursor + 8);
                        plot.vectors[v].complexValues.push_back(std::complex<double>(re, im));
                        cursor += 16;
                    } else {
                        const double val = readLittleEndianDouble(basePtr + cursor);
                        plot.vectors[v].realValues.push_back(val);
                        cursor += 8;
                    }
                }
            }
            offset += requiredBytes;
        } else {
            // ASCII Values: section
            for (int p = 0; p < numPoints; ++p) {
                for (int v = 0; v < numVariables; ++v) {
                    QString token;
                    while (readLine(data, offset, rawLine)) {
                        const QString trimmed = QString::fromUtf8(rawLine).trimmed();
                        if (trimmed.isEmpty()) {
                            continue;
                        }
                        if (v == 0) {
                            // Strip leading point index ("0\t1.0, 2.0" -> "1.0, 2.0") preserving
                            // spaces after commas in complex ASCII values.
                            qsizetype sepIdx = 0;
                            while (sepIdx < trimmed.size() && !trimmed.at(sepIdx).isSpace()) {
                                ++sepIdx;
                            }
                            const QString rest = trimmed.mid(sepIdx).trimmed();
                            token = rest.isEmpty() ? trimmed : rest;
                        } else {
                            token = trimmed;
                        }
                        break;
                    }

                    double rVal = 0.0;
                    std::complex<double> cVal{0.0, 0.0};
                    if (token.isEmpty() || !parseValueToken(token, plot.isComplex, rVal, cVal)) {
                        if (errorMessage) {
                            *errorMessage = QStringLiteral(
                                "Invalid ASCII value '%1' at point %2, variable %3.")
                                                .arg(token)
                                                .arg(p)
                                                .arg(v);
                        }
                        return std::nullopt;
                    }
                    if (plot.isComplex) {
                        plot.vectors[v].complexValues.push_back(cVal);
                    } else {
                        plot.vectors[v].realValues.push_back(rVal);
                    }
                }
            }
        }

        dataset.plots.push_back(std::move(plot));
    }

    return dataset;
}

std::optional<SimulationDataset> RawFileParser::parseFile(const QString &filePath,
                                                          QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot open .raw file: %1").arg(filePath);
        }
        return std::nullopt;
    }
    return parseBytes(file.readAll(), errorMessage);
}

} // namespace qucsse::simulation
