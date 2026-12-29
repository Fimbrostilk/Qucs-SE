#include "qucsse/core/netlist_generator.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace qucsse::core {

namespace {

struct GridPoint {
    int x = 0;
    int y = 0;

    bool operator==(const GridPoint &other) const = default;
    bool operator<(const GridPoint &other) const {
        if (y != other.y) {
            return y < other.y;
        }
        return x < other.x;
    }
};

GridPoint toGridPoint(const QPointF &pt) {
    return GridPoint{static_cast<int>(std::llround(pt.x())),
                     static_cast<int>(std::llround(pt.y()))};
}

bool pointOnSegment(const GridPoint &p, const GridPoint &a, const GridPoint &b) {
    const long long cross = static_cast<long long>(b.x - a.x) * (p.y - a.y) -
                            static_cast<long long>(b.y - a.y) * (p.x - a.x);
    if (cross != 0) {
        return false;
    }
    const int minX = std::min(a.x, b.x);
    const int maxX = std::max(a.x, b.x);
    const int minY = std::min(a.y, b.y);
    const int maxY = std::max(a.y, b.y);
    return p.x >= minX && p.x <= maxX && p.y >= minY && p.y <= maxY;
}

class UnionFind {
public:
    explicit UnionFind(int n) : m_parent(static_cast<size_t>(n)) {
        std::iota(m_parent.begin(), m_parent.end(), 0);
    }

    int find(int x) {
        while (m_parent[static_cast<size_t>(x)] != x) {
            m_parent[static_cast<size_t>(x)] =
                m_parent[static_cast<size_t>(m_parent[static_cast<size_t>(x)])];
            x = m_parent[static_cast<size_t>(x)];
        }
        return x;
    }

    void unite(int a, int b) {
        const int ra = find(a);
        const int rb = find(b);
        if (ra != rb) {
            m_parent[static_cast<size_t>(rb)] = ra;
        }
    }

private:
    std::vector<int> m_parent;
};

bool isGroundLabel(const QString &name) {
    return name == QStringLiteral("0") ||
           name.compare(QStringLiteral("GND"), Qt::CaseInsensitive) == 0;
}

struct ResolvedConnectivity {
    QMap<QString, QMap<QString, QString>> componentPinNets;
    QMap<QString, QString> wireNets;
    QMap<QString, QString> labelNets;
    QStringList warnings;
    bool hasGroundReference = false;
};

ResolvedConnectivity resolveConnectivity(const SchematicDocument &doc,
                                         const SymbolLibrary &library) {
    ResolvedConnectivity out;

    // 1. Collect all unique grid points referenced by wires, pins, and labels.
    QMap<GridPoint, int> pointIndex;
    QList<GridPoint> points;
    auto internPoint = [&](const GridPoint &gp) -> int {
        const auto it = pointIndex.constFind(gp);
        if (it != pointIndex.constEnd()) {
            return it.value();
        }
        const int idx = static_cast<int>(points.size());
        pointIndex.insert(gp, idx);
        points.push_back(gp);
        return idx;
    };

    struct WireIndices {
        QString id;
        int a = -1;
        int b = -1;
        GridPoint pa;
        GridPoint pb;
    };
    QList<WireIndices> wireList;
    wireList.reserve(doc.wires().size());
    for (const auto &wire : doc.wires()) {
        const GridPoint pa = toGridPoint(wire.start);
        const GridPoint pb = toGridPoint(wire.end);
        const int ia = internPoint(pa);
        const int ib = internPoint(pb);
        wireList.push_back({wire.id, ia, ib, pa, pb});
    }

    struct PinRef {
        QString compId;
        QString pinName;
        int pointIdx = -1;
    };
    QList<PinRef> pinRefs;
    QSet<int> groundPoints;

    struct LabelRef {
        QString id;
        QString name;
        int pointIdx = -1;
        bool isSyntheticPowerRail = false;
    };
    QList<LabelRef> labelRefs;

    for (const auto &comp : doc.components()) {
        const SymbolDefinition *sym = library.find(comp.symbolId);
        if (!sym) {
            out.warnings << QStringLiteral("Unknown symbol '%1' for component '%2'.")
                                .arg(comp.symbolId, comp.designator);
            continue;
        }
        QString railNet;
        if (sym->isPowerRail) {
            railNet = comp.parameters.value(QStringLiteral("net")).trimmed();
            if (railNet.isEmpty()) {
                railNet = comp.parameters.value(QStringLiteral("value")).trimmed();
            }
            if (railNet.isEmpty()) {
                railNet = sym->defaultNetName.trimmed();
            }
            if (railNet.isEmpty()) {
                railNet = comp.designator.trimmed();
            }
        }
        for (const auto &pin : sym->pins) {
            const QPointF scenePos =
                transformSymbolPoint(pin.position, comp.position, comp.rotationDeg, comp.mirrorX);
            const int pidx = internPoint(toGridPoint(scenePos));
            pinRefs.push_back({comp.id, pin.name, pidx});
            if (sym->isGround) {
                groundPoints.insert(pidx);
            } else if (sym->isPowerRail && !railNet.isEmpty()) {
                if (isGroundLabel(railNet)) {
                    groundPoints.insert(pidx);
                } else {
                    labelRefs.push_back({QString(), railNet, pidx, true});
                }
            }
        }
    }

    for (const auto &lbl : doc.labels()) {
        const QString trimmed = lbl.name.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        const int pidx = internPoint(toGridPoint(lbl.position));
        labelRefs.push_back({lbl.id, trimmed, pidx, false});
        if (isGroundLabel(trimmed)) {
            groundPoints.insert(pidx);
        }
    }

    // 2. Union wire endpoints and T-junctions (points lying on wire segments).
    UnionFind uf(static_cast<int>(points.size()));
    for (const auto &w : wireList) {
        uf.unite(w.a, w.b);
        for (int i = 0; i < points.size(); ++i) {
            if (i != w.a && i != w.b && pointOnSegment(points.at(i), w.pa, w.pb)) {
                uf.unite(w.a, i);
            }
        }
    }

    // 3. Unite all ground roots and all identically named net labels (case-insensitive, matching SPICE).
    int firstGroundRoot = -1;
    for (int gp : groundPoints) {
        if (firstGroundRoot < 0) {
            firstGroundRoot = uf.find(gp);
        } else {
            uf.unite(firstGroundRoot, gp);
        }
    }

    QMap<QString, int> labelKeyToRoot;
    QMap<QString, QString> labelKeyToCanonicalName;
    for (const auto &lr : labelRefs) {
        if (isGroundLabel(lr.name)) {
            continue;
        }
        const QString key = lr.name.toLower();
        const auto it = labelKeyToRoot.constFind(key);
        if (it == labelKeyToRoot.constEnd()) {
            labelKeyToRoot.insert(key, uf.find(lr.pointIdx));
            labelKeyToCanonicalName.insert(key, lr.name);
        } else {
            uf.unite(it.value(), lr.pointIdx);
        }
    }

    // 4. Determine net names per root.
    QMap<int, GridPoint> rootMinPoint;
    QMap<int, QSet<QString>> rootLabelKeys;
    QSet<int> groundRoots;

    for (int i = 0; i < points.size(); ++i) {
        const int r = uf.find(i);
        const auto it = rootMinPoint.find(r);
        if (it == rootMinPoint.end() || points.at(i) < it.value()) {
            rootMinPoint.insert(r, points.at(i));
        }
    }

    for (int gp : groundPoints) {
        groundRoots.insert(uf.find(gp));
    }

    for (const auto &lr : labelRefs) {
        const int r = uf.find(lr.pointIdx);
        if (isGroundLabel(lr.name)) {
            groundRoots.insert(r);
        } else {
            rootLabelKeys[r].insert(lr.name.toLower());
        }
    }

    out.hasGroundReference = !groundRoots.isEmpty();

    QMap<int, QString> rootToNetName;
    QSet<QString> usedLowerNetNames;
    QList<QPair<GridPoint, int>> unnamedRoots;

    for (auto it = rootMinPoint.cbegin(); it != rootMinPoint.cend(); ++it) {
        const int r = it.key();
        if (groundRoots.contains(r)) {
            rootToNetName.insert(r, QStringLiteral("0"));
            usedLowerNetNames.insert(QStringLiteral("0"));
            continue;
        }
        const QSet<QString> labelKeys = rootLabelKeys.value(r);
        if (!labelKeys.isEmpty()) {
            QStringList sorted;
            sorted.reserve(labelKeys.size());
            for (const QString &k : labelKeys) {
                sorted.push_back(labelKeyToCanonicalName.value(k, k));
            }
            std::sort(sorted.begin(), sorted.end());
            if (sorted.size() > 1) {
                out.warnings << QStringLiteral("Multiple net labels shorted together: %1")
                                    .arg(sorted.join(QStringLiteral(", ")));
            }
            rootToNetName.insert(r, sorted.first());
            usedLowerNetNames.insert(sorted.first().toLower());
        } else {
            unnamedRoots.push_back({it.value(), r});
        }
    }

    std::sort(unnamedRoots.begin(), unnamedRoots.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    int autoIdx = 1;
    for (const auto &pair : unnamedRoots) {
        QString candidate;
        do {
            candidate = QStringLiteral("N%1").arg(autoIdx++, 3, 10, QLatin1Char('0'));
        } while (usedLowerNetNames.contains(candidate.toLower()));
        usedLowerNetNames.insert(candidate.toLower());
        rootToNetName.insert(pair.second, candidate);
    }

    // Map component pins, wires, and labels to net names.
    for (const auto &pr : pinRefs) {
        const QString net = rootToNetName.value(uf.find(pr.pointIdx), QStringLiteral("NC"));
        out.componentPinNets[pr.compId].insert(pr.pinName, net);
    }
    for (const auto &w : wireList) {
        const QString net = rootToNetName.value(uf.find(w.a), QStringLiteral("NC"));
        out.wireNets.insert(w.id, net);
    }
    for (const auto &lr : labelRefs) {
        if (lr.isSyntheticPowerRail || lr.id.isEmpty()) {
            continue;
        }
        const QString net = rootToNetName.value(uf.find(lr.pointIdx), QStringLiteral("NC"));
        out.labelNets.insert(lr.id, net);
    }

    return out;
}

bool hasActiveSpiceDirective(const QStringList &lines, const QString &directivePrefixLower) {
    for (const QString &raw : lines) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('*')) ||
            trimmed.startsWith(QLatin1Char(';'))) {
            continue;
        }
        const QString low = trimmed.toLower();
        if (low.startsWith(directivePrefixLower) &&
            (low.size() == directivePrefixLower.size() ||
             low.at(directivePrefixLower.size()).isSpace())) {
            return true;
        }
    }
    return false;
}

} // namespace

NetlistDialect NetlistGenerator::dialectForEngine(const QString &engineId) {
    const QString id = engineId.trimmed().toLower();
    if (id == QStringLiteral("xyce")) {
        return NetlistDialect::Xyce;
    }
    if (id == QStringLiteral("spiceopus")) {
        return NetlistDialect::SpiceOpus;
    }
    return NetlistDialect::Ngspice;
}

bool NetlistGenerator::isSymbolCompatibleWithEngine(const SymbolDefinition &sym,
                                                    const QString &engineId) {
    const QString id = engineId.trimmed().toLower();
    if (id == QStringLiteral("lcapy")) {
        if (sym.isGround || sym.isPowerRail) {
            return true;
        }
        if (sym.id == QStringLiteral("circuitikz:opamp") ||
            sym.id == QStringLiteral("circuitikz:opamp_5pin")) {
            return true;
        }
        const QString pfx = sym.circuitikz.lcapyPrefix.trimmed().toUpper();
        return pfx == QStringLiteral("R") || pfx == QStringLiteral("C") ||
               pfx == QStringLiteral("L") || pfx == QStringLiteral("V") ||
               pfx == QStringLiteral("I") || pfx == QStringLiteral("E") ||
               pfx == QStringLiteral("G") || pfx == QStringLiteral("TF");
    }
    // SPICE engines (ngspice, xyce, spiceopus)
    return sym.isGround || sym.isPowerRail || !sym.spice.lineTemplate.trimmed().isEmpty();
}

NetlistResult NetlistGenerator::generate(const SchematicDocument &doc,
                                         const SymbolLibrary &library,
                                         NetlistDialect dialect) {
    ResolvedConnectivity conn = resolveConnectivity(doc, library);

    NetlistResult result;
    result.componentPinNets = std::move(conn.componentPinNets);
    result.wireNets = std::move(conn.wireNets);
    result.labelNets = std::move(conn.labelNets);
    result.warnings = std::move(conn.warnings);

    // Emit SPICE netlist lines.
    const QString dialectLabel = (dialect == NetlistDialect::Xyce)
                                     ? QStringLiteral("Xyce")
                                     : ((dialect == NetlistDialect::SpiceOpus)
                                            ? QStringLiteral("SpiceOpus")
                                            : QStringLiteral("NGSpice"));
    QStringList lines;
    lines << QStringLiteral("* %1 (generated by Qucs-SE for %2)").arg(doc.title(), dialectLabel);
    lines << QString();

    // Sort enabled SPICE code blocks into Header and Footer groups by order (stable).
    // Post-simulation "equations" blocks and "lcapy_code" blocks are not emitted to SPICE.
    QList<const CodeBlockInstance *> headerBlocks;
    QList<const CodeBlockInstance *> footerBlocks;
    for (const auto &cb : doc.codeBlocks()) {
        if (!cb.enabled || cb.isEquationsBlock() || cb.isLcapyBlock()) {
            continue;
        }
        if (dialect == NetlistDialect::Xyce &&
            cb.effectiveSpiceCode().contains(QStringLiteral(".control"), Qt::CaseInsensitive)) {
            result.warnings << QStringLiteral(
                "Code block '%1' uses NGSpice .control/.endc syntax which is not supported by Xyce.")
                                   .arg(cb.title);
        }
        if (cb.placement == CodeBlockPlacement::Header) {
            headerBlocks.push_back(&cb);
        } else {
            footerBlocks.push_back(&cb);
        }
    }
    auto byOrder = [](const CodeBlockInstance *a, const CodeBlockInstance *b) {
        return a->order < b->order;
    };
    std::stable_sort(headerBlocks.begin(), headerBlocks.end(), byOrder);
    std::stable_sort(footerBlocks.begin(), footerBlocks.end(), byOrder);

    static const QRegularExpression placeholderRe(QStringLiteral("\\{([^}]+)\\}"));
    static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));
    static const QRegularExpression modelDeclRe(
        QStringLiteral("^\\s*\\.(model|subckt)\\s+(\\S+)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);

    // Collect model/subckt names already defined in user directives or enabled code blocks.
    QSet<QString> definedModels;
    QString allUserSpice = doc.spiceDirectives().join(QLatin1Char('\n'));
    for (const auto *cb : headerBlocks) {
        allUserSpice += QLatin1Char('\n') + cb->effectiveSpiceCode();
    }
    for (const auto *cb : footerBlocks) {
        allUserSpice += QLatin1Char('\n') + cb->effectiveSpiceCode();
    }
    {
        auto it = modelDeclRe.globalMatch(allUserSpice);
        while (it.hasNext()) {
            const auto m = it.next();
            definedModels.insert(m.captured(1).toLower() + QLatin1Char(':') +
                                 m.captured(2).toLower());
        }
    }

    auto emitCodeBlocks = [&](const QList<const CodeBlockInstance *> &blocks) {
        for (const auto *cb : blocks) {
            const QString raw = cb->effectiveSpiceCode().trimmed();
            if (raw.isEmpty()) {
                continue;
            }
            if (!cb->title.trimmed().isEmpty()) {
                lines << QStringLiteral("* [%1]").arg(cb->title.trimmed());
            }
            for (const QString &l : raw.split(lineSplitRe)) {
                lines << l;
            }
            lines << QString();
        }
    };

    if (!headerBlocks.isEmpty()) {
        emitCodeBlocks(headerBlocks);
    }

    QStringList autoModels;
    QSet<QString> seenAutoModels;
    int emittedComponents = 0;

    for (const auto &comp : doc.components()) {
        const SymbolDefinition *sym = library.find(comp.symbolId);
        if (!sym || sym->isGround || sym->isPowerRail || sym->spice.lineTemplate.trimmed().isEmpty()) {
            continue;
        }

        const QMap<QString, QString> pinMap = result.componentPinNets.value(comp.id);
        const QString &line = sym->spice.lineTemplate;

        QString expanded;
        qsizetype lastPos = 0;
        auto matches = placeholderRe.globalMatch(line);
        while (matches.hasNext()) {
            const auto match = matches.next();
            expanded += line.mid(lastPos, match.capturedStart() - lastPos);
            const QString token = match.captured(1).trimmed();

            if (token == QStringLiteral("designator")) {
                expanded += comp.designator;
            } else if (token.startsWith(QStringLiteral("pin:"))) {
                const QString pinName = token.mid(4);
                const QString net = pinMap.value(pinName, QStringLiteral("NC"));
                expanded += net;
            } else {
                QString val = comp.parameters.value(token);
                if (val.isEmpty()) {
                    val = sym->spice.defaultParams.value(token);
                }
                expanded += val;
            }
            lastPos = match.capturedEnd();
        }
        expanded += line.mid(lastPos);
        lines << expanded.trimmed();
        ++emittedComponents;

        // Collect default .model / .subckt / .include lines referenced by this symbol.
        for (const QString &modelEntry : sym->spice.defaultModels) {
            const QString trimmedModel = modelEntry.trimmed();
            if (trimmedModel.isEmpty() || seenAutoModels.contains(trimmedModel)) {
                continue;
            }
            const auto m = modelDeclRe.match(trimmedModel);
            if (m.hasMatch()) {
                const QString key =
                    m.captured(1).toLower() + QLatin1Char(':') + m.captured(2).toLower();
                if (definedModels.contains(key)) {
                    continue;
                }
                definedModels.insert(key);
            }
            seenAutoModels.insert(trimmedModel);
            autoModels.push_back(trimmedModel);
        }
    }

    if (emittedComponents > 0 && !conn.hasGroundReference) {
        result.warnings << QStringLiteral(
            "No ground reference (node 0) found. Add a Ground symbol or '0' net label.");
    }

    if (!autoModels.isEmpty()) {
        lines << QString();
        lines << QStringLiteral("* Default symbol models & subcircuits");
        for (const QString &m : autoModels) {
            lines << m;
        }
    }

    if (!footerBlocks.isEmpty()) {
        lines << QString();
        emitCodeBlocks(footerBlocks);
    }

    if (!doc.spiceDirectives().isEmpty()) {
        lines << QString();
        for (const QString &directive : doc.spiceDirectives()) {
            const QString trimmed = directive.trimmed();
            if (!trimmed.isEmpty()) {
                lines << trimmed;
            }
        }
    }

    if (dialect == NetlistDialect::Xyce) {
        if (!hasActiveSpiceDirective(lines, QStringLiteral(".print"))) {
            if (hasActiveSpiceDirective(lines, QStringLiteral(".tran"))) {
                lines << QStringLiteral(".PRINT TRAN FORMAT=RAW V(*) I(*)");
            }
            if (hasActiveSpiceDirective(lines, QStringLiteral(".ac"))) {
                lines << QStringLiteral(".PRINT AC FORMAT=RAW V(*) I(*)");
            }
            if (hasActiveSpiceDirective(lines, QStringLiteral(".dc"))) {
                lines << QStringLiteral(".PRINT DC FORMAT=RAW V(*) I(*)");
            }
        }
    }

    if (!hasActiveSpiceDirective(lines, QStringLiteral(".end"))) {
        lines << QString();
        lines << QStringLiteral(".end");
    }

    result.netlist = lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
    return result;
}

QString NetlistGenerator::resolveNetAtPoint(const SchematicDocument &doc,
                                            const SymbolLibrary &library,
                                            const QPointF &scenePos,
                                            double tolerance) {
    const ResolvedConnectivity conn = resolveConnectivity(doc, library);
    const double tolSq = tolerance * tolerance;

    auto distSq = [](const QPointF &a, const QPointF &b) {
        const double dx = a.x() - b.x();
        const double dy = a.y() - b.y();
        return dx * dx + dy * dy;
    };

    // 1. Check net labels first
    for (const auto &lbl : doc.labels()) {
        if (distSq(scenePos, lbl.position) <= tolSq) {
            return conn.labelNets.value(lbl.id);
        }
    }

    // 2. Check component pins
    for (const auto &comp : doc.components()) {
        const auto *sym = library.find(comp.symbolId);
        if (!sym) {
            continue;
        }
        const auto pinMap = conn.componentPinNets.value(comp.id);
        for (const auto &pin : sym->pins) {
            const QPointF sp =
                transformSymbolPoint(pin.position, comp.position, comp.rotationDeg, comp.mirrorX);
            if (distSq(scenePos, sp) <= tolSq) {
                return pinMap.value(pin.name);
            }
        }
    }

    // 3. Check distance to wire segments
    double bestDistSq = tolSq;
    QString bestNet;
    for (const auto &w : doc.wires()) {
        const double dx = w.end.x() - w.start.x();
        const double dy = w.end.y() - w.start.y();
        const double lenSq = dx * dx + dy * dy;
        double t = 0.0;
        if (lenSq > 1e-9) {
            t = std::clamp(((scenePos.x() - w.start.x()) * dx + (scenePos.y() - w.start.y()) * dy) /
                               lenSq,
                           0.0, 1.0);
        }
        const QPointF proj(w.start.x() + t * dx, w.start.y() + t * dy);
        const double dSq = distSq(scenePos, proj);
        if (dSq <= bestDistSq) {
            bestDistSq = dSq;
            bestNet = conn.wireNets.value(w.id);
        }
    }

    return bestNet;
}

} // namespace qucsse::core
