#include "qucsse/core/subckt_parser.h"

#include <QFile>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>
#include <cmath>

namespace qucsse::core {

namespace {

QString stripInlineComment(const QString &line) {
    // SPICE comments starting with ';' or '$' (outside matching single/double quotes)
    QChar quoteChar;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (quoteChar.isNull()) {
            if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
                quoteChar = ch;
            } else if (ch == QLatin1Char(';') || ch == QLatin1Char('$')) {
                return line.left(i);
            }
        } else if (ch == quoteChar) {
            quoteChar = QChar();
        }
    }
    return line;
}

QString sanitizeId(const QString &name) {
    QString out;
    out.reserve(name.size());
    for (const QChar ch : name) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
            out.append(ch);
        } else {
            out.append(QLatin1Char('_'));
        }
    }
    return out.isEmpty() ? QStringLiteral("subckt") : out;
}

} // namespace

QList<SubcktDefinition> SubcktParser::parseText(const QString &spiceText) {
    // 1. Normalize line endings and join SPICE '+' continuation lines.
    static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));
    static const QRegularExpression wsRe(QStringLiteral("\\s+"));
    static const QRegularExpression eqSpaceRe(QStringLiteral("\\s*=\\s*"));

    const QStringList rawLines = spiceText.split(lineSplitRe);
    QStringList logicalLines;
    QList<QStringList> rawGroups;

    for (const QString &raw : rawLines) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('*'))) {
            if (!rawGroups.isEmpty()) {
                rawGroups.last().append(raw);
            }
            continue;
        }
        if (trimmed.startsWith(QLatin1Char('+')) && !logicalLines.isEmpty()) {
            logicalLines.last().append(QLatin1Char(' '));
            logicalLines.last().append(stripInlineComment(trimmed.mid(1)).trimmed());
            rawGroups.last().append(raw);
        } else {
            logicalLines.append(stripInlineComment(trimmed).trimmed());
            rawGroups.append({raw});
        }
    }

    QList<SubcktDefinition> defs;
    int nestingDepth = 0;
    SubcktDefinition current;
    QStringList currentRaw;

    for (qsizetype i = 0; i < logicalLines.size(); ++i) {
        const QString &line = logicalLines.at(i);
        const QString lower = line.toLower();
        const bool isSubcktHeader = lower.startsWith(QStringLiteral(".subckt")) &&
                                    (line.size() == 7 || line.at(7).isSpace());
        const bool isEnds = lower.startsWith(QStringLiteral(".ends")) &&
                            (line.size() == 5 || line.at(5).isSpace());

        if (isSubcktHeader) {
            if (nestingDepth > 0) {
                // Nested .subckt inside the outer definition: track nesting depth and preserve raw text.
                ++nestingDepth;
                currentRaw.append(rawGroups.at(i));
                continue;
            }
            // Collapse spaces around '=' so `PARAMS: a = 1` parses as `a=1`.
            QString normalized = line;
            normalized.replace(eqSpaceRe, QStringLiteral("="));
            const QStringList tokens = normalized.split(wsRe, Qt::SkipEmptyParts);
            if (tokens.size() < 2) {
                continue;
            }
            current = SubcktDefinition{};
            current.name = tokens.at(1);
            currentRaw.clear();
            currentRaw.append(rawGroups.at(i));

            bool inParams = false;
            for (qsizetype t = 2; t < tokens.size(); ++t) {
                const QString &tok = tokens.at(t);
                if (tok.compare(QStringLiteral("params:"), Qt::CaseInsensitive) == 0) {
                    inParams = true;
                    continue;
                }
                const qsizetype eq = tok.indexOf(QLatin1Char('='));
                if (inParams || eq > 0) {
                    inParams = true;
                    if (eq > 0) {
                        const QString key = tok.left(eq).trimmed();
                        const QString val = tok.mid(eq + 1).trimmed();
                        if (!key.isEmpty()) {
                            current.defaultParams.insert(key, val);
                        }
                    }
                } else {
                    current.pins.append(tok);
                }
            }
            nestingDepth = 1;
            continue;
        }

        if (nestingDepth > 0) {
            currentRaw.append(rawGroups.at(i));
            if (isEnds) {
                --nestingDepth;
                if (nestingDepth == 0) {
                    current.rawText = currentRaw.join(QLatin1Char('\n')).trimmed();
                    defs.append(std::move(current));
                    current = SubcktDefinition{};
                    currentRaw.clear();
                }
            }
        }
    }

    // Handle a snippet that omitted .ends
    if (nestingDepth > 0 && !current.name.isEmpty()) {
        currentRaw.append(QStringLiteral(".ends %1").arg(current.name));
        current.rawText = currentRaw.join(QLatin1Char('\n')).trimmed();
        defs.append(std::move(current));
    }

    return defs;
}

QList<SubcktDefinition> SubcktParser::parseFile(const QString &filePath, QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot open SPICE file: %1 (%2)")
                                .arg(filePath, file.errorString());
        }
        return {};
    }
    QTextStream stream(&file);
    return parseText(stream.readAll());
}

SymbolDefinition SubcktParser::generateSymbol(const SubcktDefinition &subckt,
                                              const SubcktSymbolOptions &options) {
    SymbolDefinition sym;
    sym.schemaVersion = 1;
    sym.id = options.symbolId.trimmed().isEmpty()
                 ? QStringLiteral("custom:%1").arg(sanitizeId(subckt.name))
                 : options.symbolId.trimmed();
    sym.name = options.displayName.trimmed().isEmpty() ? subckt.name : options.displayName.trimmed();
    sym.category =
        options.category.trimmed().isEmpty() ? QStringLiteral("Custom") : options.category.trimmed();
    sym.style = QStringLiteral("custom");
    sym.isGround = false;
    sym.isPowerRail = false;

    sym.spice.prefix = QStringLiteral("X");
    sym.spice.defaultParams = subckt.defaultParams;

    QStringList tmplParts;
    tmplParts << QStringLiteral("{designator}");
    for (const QString &pinName : subckt.pins) {
        tmplParts << QStringLiteral("{pin:%1}").arg(pinName);
    }
    tmplParts << subckt.name;
    for (auto it = subckt.defaultParams.cbegin(); it != subckt.defaultParams.cend(); ++it) {
        tmplParts << QStringLiteral("%1={%1}").arg(it.key());
    }
    sym.spice.lineTemplate = tmplParts.join(QLatin1Char(' '));

    if (!options.includeFilePath.trimmed().isEmpty()) {
        sym.spice.defaultModels << QStringLiteral(".include \"%1\"")
                                       .arg(options.includeFilePath.trimmed());
    } else if (options.embedDefinition && !subckt.rawText.trimmed().isEmpty()) {
        sym.spice.defaultModels << subckt.rawText.trimmed();
    }

    sym.circuitikz.element = QStringLiteral("dipchip");
    sym.circuitikz.lcapyPrefix = QStringLiteral("X");

    // Layout pins cleanly on the 20-unit grid.
    const int nPins = static_cast<int>(subckt.pins.size());
    const int leftCount = options.splitLeftRight ? (nPins + 1) / 2 : nPins;
    const int rightCount = options.splitLeftRight ? (nPins - leftCount) : 0;
    const int rows = std::max({1, leftCount, rightCount});

    const double pinStep = 20.0;
    const double bodyHalfW = 40.0;
    const double pinLeadLen = 20.0;
    const double pinXLeft = -(bodyHalfW + pinLeadLen);  // -60
    const double pinXRight = +(bodyHalfW + pinLeadLen); // +60

    // Center rows symmetrically on 20-unit grid multiples.
    const double firstRowY = -std::floor((rows - 1) / 2.0) * pinStep;
    const double topY = firstRowY - 20.0;
    const double bottomY = firstRowY + (rows - 1) * pinStep + 20.0;

    // Body rectangle
    SymbolPrimitive body;
    body.type = PrimitiveType::Rect;
    body.rect = QRectF(-bodyHalfW, topY, bodyHalfW * 2.0, bottomY - topY);
    body.role = QStringLiteral("component");
    sym.primitives.push_back(body);

    // Subcircuit title text centered inside top of box
    SymbolPrimitive titleText;
    titleText.type = PrimitiveType::Text;
    titleText.p1 = QPointF(-bodyHalfW + 8.0, topY + 13.0);
    titleText.text = subckt.name;
    titleText.fontSize = 8.5;
    titleText.role = QStringLiteral("accent");
    sym.primitives.push_back(titleText);

    // Left pins
    for (int i = 0; i < leftCount; ++i) {
        const double y = firstRowY + i * pinStep;
        const QString &pinName = subckt.pins.at(i);

        sym.pins.push_back(SymbolPin{pinName, QPointF(pinXLeft, y), QStringLiteral("left")});

        SymbolPrimitive lead;
        lead.type = PrimitiveType::Line;
        lead.p1 = QPointF(pinXLeft, y);
        lead.p2 = QPointF(-bodyHalfW, y);
        lead.role = QStringLiteral("component");
        sym.primitives.push_back(lead);

        SymbolPrimitive lbl;
        lbl.type = PrimitiveType::Text;
        lbl.p1 = QPointF(-bodyHalfW + 4.0, y + 3.0);
        lbl.text = pinName;
        lbl.fontSize = 7.5;
        lbl.role = QStringLiteral("component");
        sym.primitives.push_back(lbl);
    }

    // Right pins
    for (int i = 0; i < rightCount; ++i) {
        const double y = firstRowY + i * pinStep;
        const QString &pinName = subckt.pins.at(leftCount + i);

        sym.pins.push_back(SymbolPin{pinName, QPointF(pinXRight, y), QStringLiteral("right")});

        SymbolPrimitive lead;
        lead.type = PrimitiveType::Line;
        lead.p1 = QPointF(bodyHalfW, y);
        lead.p2 = QPointF(pinXRight, y);
        lead.role = QStringLiteral("component");
        sym.primitives.push_back(lead);

        SymbolPrimitive lbl;
        lbl.type = PrimitiveType::Text;
        const double approxW = std::min(34.0, pinName.size() * 4.8);
        lbl.p1 = QPointF(bodyHalfW - approxW - 4.0, y + 3.0);
        lbl.text = pinName;
        lbl.fontSize = 7.5;
        lbl.role = QStringLiteral("component");
        sym.primitives.push_back(lbl);
    }

    sym.labelOffset = QPointF(0.0, topY - 12.0);
    sym.valueOffset = QPointF(0.0, bottomY + 14.0);
    return sym;
}

} // namespace qucsse::core
