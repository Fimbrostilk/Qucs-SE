#include "qucsse/core/schematic_document.h"

#include <QCryptographicHash>
#include <QSet>
#include <QUuid>

namespace qucsse::core {

QString ComponentInstance::value() const {
    return parameters.value(QStringLiteral("value"));
}

void ComponentInstance::setValue(const QString &val) {
    parameters.insert(QStringLiteral("value"), val);
}

QString CodeBlockInstance::effectiveSpiceCode() const {
    return code;
}

QString SymbolicCardInstance::computeSourceHash() const {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const QByteArrayView sep("\0", 1);
    if (isTexBlock()) {
        hash.addData(QByteArrayView("tex_block\0", 10));
        hash.addData(texCode.toUtf8());
        hash.addData(sep);
        hash.addData(texAdvancedMode ? QByteArrayView("1\0", 2) : QByteArrayView("0\0", 2));
        if (texAdvancedMode) {
            hash.addData(texPreamble.toUtf8());
        }
    } else {
        hash.addData(analysisType.toUtf8());
        hash.addData(sep);
        hash.addData(latex.toUtf8());
    }
    return QString::fromLatin1(hash.result().toHex());
}

bool SymbolicCardInstance::hasFreshCachedSvg() const {
    if (cachedSvg.trimmed().isEmpty()) {
        return false;
    }
    if (cachedSvgHash.trimmed().isEmpty()) {
        return true;
    }
    return cachedSvgHash == computeSourceHash();
}

SchematicDocument::SchematicDocument(QString title) : m_title(std::move(title)) {}

const QString &SchematicDocument::title() const {
    return m_title;
}

void SchematicDocument::setTitle(const QString &title) {
    m_title = title;
}

const QString &SchematicDocument::filePath() const {
    return m_filePath;
}

void SchematicDocument::setFilePath(const QString &filePath) {
    m_filePath = filePath;
}

int SchematicDocument::gridStep() const {
    return m_gridStep;
}

void SchematicDocument::setGridStep(int step) {
    if (step >= 5) {
        m_gridStep = step;
    }
}

const QString &SchematicDocument::simulationEngine() const {
    return m_simulationEngine;
}

void SchematicDocument::setSimulationEngine(const QString &engineId) {
    const QString trimmed = engineId.trimmed().toLower();
    if (!trimmed.isEmpty()) {
        m_simulationEngine = trimmed;
    }
}

const QString &SchematicDocument::notebookPath() const {
    return m_notebookPath;
}

void SchematicDocument::setNotebookPath(const QString &path) {
    m_notebookPath = path.trimmed();
}

const QList<ComponentInstance> &SchematicDocument::components() const {
    return m_components;
}

ComponentInstance *SchematicDocument::findComponent(const QString &id) {
    for (auto &comp : m_components) {
        if (comp.id == id) {
            return &comp;
        }
    }
    return nullptr;
}

const ComponentInstance *SchematicDocument::findComponent(const QString &id) const {
    for (const auto &comp : m_components) {
        if (comp.id == id) {
            return &comp;
        }
    }
    return nullptr;
}

void SchematicDocument::addComponent(ComponentInstance component) {
    if (component.id.isEmpty()) {
        component.id = generateId(QStringLiteral("comp"));
    }
    m_components.push_back(std::move(component));
}

bool SchematicDocument::removeComponent(const QString &id) {
    for (int i = 0; i < m_components.size(); ++i) {
        if (m_components.at(i).id == id) {
            m_components.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearComponents() {
    m_components.clear();
}

const QList<WireSegment> &SchematicDocument::wires() const {
    return m_wires;
}

WireSegment *SchematicDocument::findWire(const QString &id) {
    for (auto &w : m_wires) {
        if (w.id == id) {
            return &w;
        }
    }
    return nullptr;
}

const WireSegment *SchematicDocument::findWire(const QString &id) const {
    for (const auto &w : m_wires) {
        if (w.id == id) {
            return &w;
        }
    }
    return nullptr;
}

void SchematicDocument::addWire(WireSegment wire) {
    if (wire.id.isEmpty()) {
        wire.id = generateId(QStringLiteral("wire"));
    }
    m_wires.push_back(std::move(wire));
}

bool SchematicDocument::removeWire(const QString &id) {
    for (int i = 0; i < m_wires.size(); ++i) {
        if (m_wires.at(i).id == id) {
            m_wires.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearWires() {
    m_wires.clear();
}

const QList<NetLabel> &SchematicDocument::labels() const {
    return m_labels;
}

NetLabel *SchematicDocument::findLabel(const QString &id) {
    for (auto &lbl : m_labels) {
        if (lbl.id == id) {
            return &lbl;
        }
    }
    return nullptr;
}

const NetLabel *SchematicDocument::findLabel(const QString &id) const {
    for (const auto &lbl : m_labels) {
        if (lbl.id == id) {
            return &lbl;
        }
    }
    return nullptr;
}

void SchematicDocument::addLabel(NetLabel label) {
    if (label.id.isEmpty()) {
        label.id = generateId(QStringLiteral("lbl"));
    }
    m_labels.push_back(std::move(label));
}

bool SchematicDocument::removeLabel(const QString &id) {
    for (int i = 0; i < m_labels.size(); ++i) {
        if (m_labels.at(i).id == id) {
            m_labels.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearLabels() {
    m_labels.clear();
}

const QStringList &SchematicDocument::spiceDirectives() const {
    return m_spiceDirectives;
}

void SchematicDocument::setSpiceDirectives(const QStringList &directives) {
    m_spiceDirectives = directives;
}

void SchematicDocument::addSpiceDirective(const QString &directive) {
    m_spiceDirectives.push_back(directive);
}

void SchematicDocument::clearSpiceDirectives() {
    m_spiceDirectives.clear();
}

const QList<CodeBlockInstance> &SchematicDocument::codeBlocks() const {
    return m_codeBlocks;
}

CodeBlockInstance *SchematicDocument::findCodeBlock(const QString &id) {
    for (auto &cb : m_codeBlocks) {
        if (cb.id == id) {
            return &cb;
        }
    }
    return nullptr;
}

const CodeBlockInstance *SchematicDocument::findCodeBlock(const QString &id) const {
    for (const auto &cb : m_codeBlocks) {
        if (cb.id == id) {
            return &cb;
        }
    }
    return nullptr;
}

void SchematicDocument::addCodeBlock(CodeBlockInstance block) {
    if (block.id.isEmpty()) {
        block.id = generateId(QStringLiteral("code"));
    }
    m_codeBlocks.push_back(std::move(block));
}

bool SchematicDocument::removeCodeBlock(const QString &id) {
    for (int i = 0; i < m_codeBlocks.size(); ++i) {
        if (m_codeBlocks.at(i).id == id) {
            m_codeBlocks.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearCodeBlocks() {
    m_codeBlocks.clear();
}

const QList<EmbeddedPlotInstance> &SchematicDocument::embeddedPlots() const {
    return m_embeddedPlots;
}

EmbeddedPlotInstance *SchematicDocument::findEmbeddedPlot(const QString &id) {
    for (auto &ep : m_embeddedPlots) {
        if (ep.id == id) {
            return &ep;
        }
    }
    return nullptr;
}

const EmbeddedPlotInstance *SchematicDocument::findEmbeddedPlot(const QString &id) const {
    for (const auto &ep : m_embeddedPlots) {
        if (ep.id == id) {
            return &ep;
        }
    }
    return nullptr;
}

void SchematicDocument::addEmbeddedPlot(EmbeddedPlotInstance plot) {
    if (plot.id.isEmpty()) {
        plot.id = generateId(QStringLiteral("eplot"));
    }
    m_embeddedPlots.push_back(std::move(plot));
}

bool SchematicDocument::removeEmbeddedPlot(const QString &id) {
    for (int i = 0; i < m_embeddedPlots.size(); ++i) {
        if (m_embeddedPlots.at(i).id == id) {
            m_embeddedPlots.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearEmbeddedPlots() {
    m_embeddedPlots.clear();
}

const QList<ResultTableInstance> &SchematicDocument::resultTables() const {
    return m_resultTables;
}

ResultTableInstance *SchematicDocument::findResultTable(const QString &id) {
    for (auto &rt : m_resultTables) {
        if (rt.id == id) {
            return &rt;
        }
    }
    return nullptr;
}

const ResultTableInstance *SchematicDocument::findResultTable(const QString &id) const {
    for (const auto &rt : m_resultTables) {
        if (rt.id == id) {
            return &rt;
        }
    }
    return nullptr;
}

void SchematicDocument::addResultTable(ResultTableInstance table) {
    if (table.id.isEmpty()) {
        table.id = generateId(QStringLiteral("table"));
    }
    m_resultTables.push_back(std::move(table));
}

bool SchematicDocument::removeResultTable(const QString &id) {
    for (int i = 0; i < m_resultTables.size(); ++i) {
        if (m_resultTables.at(i).id == id) {
            m_resultTables.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearResultTables() {
    m_resultTables.clear();
}

const QList<SymbolicCardInstance> &SchematicDocument::symbolicCards() const {
    return m_symbolicCards;
}

SymbolicCardInstance *SchematicDocument::findSymbolicCard(const QString &id) {
    for (auto &sc : m_symbolicCards) {
        if (sc.id == id) {
            return &sc;
        }
    }
    return nullptr;
}

const SymbolicCardInstance *SchematicDocument::findSymbolicCard(const QString &id) const {
    for (const auto &sc : m_symbolicCards) {
        if (sc.id == id) {
            return &sc;
        }
    }
    return nullptr;
}

void SchematicDocument::addSymbolicCard(SymbolicCardInstance card) {
    if (card.id.isEmpty()) {
        card.id = generateId(QStringLiteral("sym"));
    }
    m_symbolicCards.push_back(std::move(card));
}

bool SchematicDocument::removeSymbolicCard(const QString &id) {
    for (int i = 0; i < m_symbolicCards.size(); ++i) {
        if (m_symbolicCards.at(i).id == id) {
            m_symbolicCards.removeAt(i);
            return true;
        }
    }
    return false;
}

void SchematicDocument::clearSymbolicCards() {
    m_symbolicCards.clear();
}

const QList<QJsonObject> &SchematicDocument::workspacePlots() const {
    return m_workspacePlots;
}

void SchematicDocument::setWorkspacePlots(QList<QJsonObject> plots) {
    m_workspacePlots = std::move(plots);
}

QString SchematicDocument::nextDesignator(const QString &prefix) const {
    const QString effectivePrefix = prefix.isEmpty() ? QStringLiteral("X") : prefix;
    QSet<QString> existing;
    for (const auto &comp : m_components) {
        existing.insert(comp.designator);
    }
    int n = 1;
    while (existing.contains(QStringLiteral("%1%2").arg(effectivePrefix).arg(n))) {
        ++n;
    }
    return QStringLiteral("%1%2").arg(effectivePrefix).arg(n);
}

QString SchematicDocument::generateId(const QString &prefix) {
    const QString raw = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    return QStringLiteral("%1-%2").arg(prefix, raw);
}

SchematicDocument SchematicDocument::createStarterRcFilter() {
    SchematicDocument doc(QStringLiteral("RC Low-Pass Filter"));

    ComponentInstance v1;
    v1.id = QStringLiteral("comp-v1");
    v1.designator = QStringLiteral("V1");
    v1.symbolId = QStringLiteral("circuitikz:vsource");
    v1.position = QPointF(-140.0, 0.0);
    v1.textOffset = QPointF(-70.0, 0.0);
    v1.parameters = {{QStringLiteral("value"),
                      QStringLiteral("DC 0 AC 1 PULSE(0 5 1u 10n 10n 500u 1m)")}};
    v1.showValue = false;
    v1.annotation = QStringLiteral("AC 1V / Pulse 0-5V");
    v1.waveformBadge = QStringLiteral("auto");
    doc.addComponent(std::move(v1));

    ComponentInstance r1;
    r1.id = QStringLiteral("comp-r1");
    r1.designator = QStringLiteral("R1");
    r1.symbolId = QStringLiteral("circuitikz:R");
    r1.position = QPointF(-20.0, -40.0);
    r1.parameters = {{QStringLiteral("value"), QStringLiteral("1k")}};
    doc.addComponent(std::move(r1));

    ComponentInstance c1;
    c1.id = QStringLiteral("comp-c1");
    c1.designator = QStringLiteral("C1");
    c1.symbolId = QStringLiteral("circuitikz:C");
    c1.position = QPointF(80.0, 0.0);
    c1.rotationDeg = 90;
    c1.parameters = {{QStringLiteral("value"), QStringLiteral("100n")}};
    doc.addComponent(std::move(c1));

    ComponentInstance gnd1;
    gnd1.id = QStringLiteral("comp-gnd1");
    gnd1.designator = QStringLiteral("GND1");
    gnd1.symbolId = QStringLiteral("circuitikz:ground");
    gnd1.position = QPointF(-20.0, 40.0);
    doc.addComponent(std::move(gnd1));

    doc.addWire({QStringLiteral("wire-1"), QPointF(-140.0, -40.0), QPointF(-60.0, -40.0)});
    doc.addWire({QStringLiteral("wire-2"), QPointF(20.0, -40.0), QPointF(80.0, -40.0)});
    doc.addWire({QStringLiteral("wire-3"), QPointF(-140.0, 40.0), QPointF(-20.0, 40.0)});
    doc.addWire({QStringLiteral("wire-4"), QPointF(-20.0, 40.0), QPointF(80.0, 40.0)});

    doc.addLabel({QStringLiteral("lbl-in"), QStringLiteral("in"), QPointF(-100.0, -40.0),
                  QPointF(-14.0, -18.0)});
    doc.addLabel({QStringLiteral("lbl-out"), QStringLiteral("out"), QPointF(60.0, -40.0),
                  QPointF(14.0, -18.0)});

    CodeBlockInstance simBlock;
    simBlock.id = QStringLiteral("code-sim");
    simBlock.title = QStringLiteral("Simulation");
    simBlock.kind = QStringLiteral("spice_code");
    simBlock.code = QStringLiteral(".ac dec 20 10 1Meg\n.tran 5u 2m");
    simBlock.position = QPointF(-140.0, 120.0);
    simBlock.showCode = true;
    simBlock.enabled = true;
    simBlock.placement = CodeBlockPlacement::Footer;
    simBlock.order = 0;
    doc.addCodeBlock(std::move(simBlock));

    return doc;
}

} // namespace qucsse::core
