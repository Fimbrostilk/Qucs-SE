#include "qucsse/core/schematic_document.h"

#include <QCryptographicHash>
#include <QSet>
#include <QUuid>

namespace qucsse::core {

namespace {

template <typename T>
T *findById(QList<T> &list, const QString &id) {
    for (auto &item : list) {
        if (item.id == id) {
            return &item;
        }
    }
    return nullptr;
}

template <typename T>
const T *findById(const QList<T> &list, const QString &id) {
    for (const auto &item : list) {
        if (item.id == id) {
            return &item;
        }
    }
    return nullptr;
}

template <typename T>
void addWithId(QList<T> &list, T item, const QString &prefix) {
    if (item.id.isEmpty()) {
        item.id = SchematicDocument::generateId(prefix);
    }
    list.push_back(std::move(item));
}

template <typename T>
bool removeById(QList<T> &list, const QString &id) {
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list.at(i).id == id) {
            list.removeAt(i);
            return true;
        }
    }
    return false;
}

} // namespace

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

const QString &SchematicDocument::title() const { return m_title; }
void SchematicDocument::setTitle(const QString &title) { m_title = title; }

const QString &SchematicDocument::filePath() const { return m_filePath; }
void SchematicDocument::setFilePath(const QString &filePath) { m_filePath = filePath; }

int SchematicDocument::gridStep() const { return m_gridStep; }
void SchematicDocument::setGridStep(int step) {
    if (step >= 5) {
        m_gridStep = step;
    }
}

const QString &SchematicDocument::simulationEngine() const { return m_simulationEngine; }
void SchematicDocument::setSimulationEngine(const QString &engineId) {
    const QString trimmed = engineId.trimmed().toLower();
    if (!trimmed.isEmpty()) {
        m_simulationEngine = trimmed;
    }
}

const QString &SchematicDocument::notebookPath() const { return m_notebookPath; }
void SchematicDocument::setNotebookPath(const QString &path) { m_notebookPath = path.trimmed(); }

// Components
const QList<ComponentInstance> &SchematicDocument::components() const { return m_components; }
ComponentInstance *SchematicDocument::findComponent(const QString &id) { return findById(m_components, id); }
const ComponentInstance *SchematicDocument::findComponent(const QString &id) const { return findById(m_components, id); }
void SchematicDocument::addComponent(ComponentInstance component) { addWithId(m_components, std::move(component), QStringLiteral("comp")); }
bool SchematicDocument::removeComponent(const QString &id) { return removeById(m_components, id); }
void SchematicDocument::clearComponents() { m_components.clear(); }

// Wires
const QList<WireSegment> &SchematicDocument::wires() const { return m_wires; }
WireSegment *SchematicDocument::findWire(const QString &id) { return findById(m_wires, id); }
const WireSegment *SchematicDocument::findWire(const QString &id) const { return findById(m_wires, id); }
void SchematicDocument::addWire(WireSegment wire) { addWithId(m_wires, std::move(wire), QStringLiteral("wire")); }
bool SchematicDocument::removeWire(const QString &id) { return removeById(m_wires, id); }
void SchematicDocument::clearWires() { m_wires.clear(); }

// Labels
const QList<NetLabel> &SchematicDocument::labels() const { return m_labels; }
NetLabel *SchematicDocument::findLabel(const QString &id) { return findById(m_labels, id); }
const NetLabel *SchematicDocument::findLabel(const QString &id) const { return findById(m_labels, id); }
void SchematicDocument::addLabel(NetLabel label) { addWithId(m_labels, std::move(label), QStringLiteral("lbl")); }
bool SchematicDocument::removeLabel(const QString &id) { return removeById(m_labels, id); }
void SchematicDocument::clearLabels() { m_labels.clear(); }

// Legacy SPICE directives
const QStringList &SchematicDocument::spiceDirectives() const { return m_spiceDirectives; }
void SchematicDocument::setSpiceDirectives(const QStringList &directives) { m_spiceDirectives = directives; }
void SchematicDocument::addSpiceDirective(const QString &directive) { m_spiceDirectives.push_back(directive); }
void SchematicDocument::clearSpiceDirectives() { m_spiceDirectives.clear(); }

// Code blocks
const QList<CodeBlockInstance> &SchematicDocument::codeBlocks() const { return m_codeBlocks; }
CodeBlockInstance *SchematicDocument::findCodeBlock(const QString &id) { return findById(m_codeBlocks, id); }
const CodeBlockInstance *SchematicDocument::findCodeBlock(const QString &id) const { return findById(m_codeBlocks, id); }
void SchematicDocument::addCodeBlock(CodeBlockInstance block) { addWithId(m_codeBlocks, std::move(block), QStringLiteral("code")); }
bool SchematicDocument::removeCodeBlock(const QString &id) { return removeById(m_codeBlocks, id); }
void SchematicDocument::clearCodeBlocks() { m_codeBlocks.clear(); }

// Embedded plots
const QList<EmbeddedPlotInstance> &SchematicDocument::embeddedPlots() const { return m_embeddedPlots; }
EmbeddedPlotInstance *SchematicDocument::findEmbeddedPlot(const QString &id) { return findById(m_embeddedPlots, id); }
const EmbeddedPlotInstance *SchematicDocument::findEmbeddedPlot(const QString &id) const { return findById(m_embeddedPlots, id); }
void SchematicDocument::addEmbeddedPlot(EmbeddedPlotInstance plot) { addWithId(m_embeddedPlots, std::move(plot), QStringLiteral("eplot")); }
bool SchematicDocument::removeEmbeddedPlot(const QString &id) { return removeById(m_embeddedPlots, id); }
void SchematicDocument::clearEmbeddedPlots() { m_embeddedPlots.clear(); }

// Result tables
const QList<ResultTableInstance> &SchematicDocument::resultTables() const { return m_resultTables; }
ResultTableInstance *SchematicDocument::findResultTable(const QString &id) { return findById(m_resultTables, id); }
const ResultTableInstance *SchematicDocument::findResultTable(const QString &id) const { return findById(m_resultTables, id); }
void SchematicDocument::addResultTable(ResultTableInstance table) { addWithId(m_resultTables, std::move(table), QStringLiteral("table")); }
bool SchematicDocument::removeResultTable(const QString &id) { return removeById(m_resultTables, id); }
void SchematicDocument::clearResultTables() { m_resultTables.clear(); }

// Symbolic cards
const QList<SymbolicCardInstance> &SchematicDocument::symbolicCards() const { return m_symbolicCards; }
SymbolicCardInstance *SchematicDocument::findSymbolicCard(const QString &id) { return findById(m_symbolicCards, id); }
const SymbolicCardInstance *SchematicDocument::findSymbolicCard(const QString &id) const { return findById(m_symbolicCards, id); }
void SchematicDocument::addSymbolicCard(SymbolicCardInstance card) { addWithId(m_symbolicCards, std::move(card), QStringLiteral("sym")); }
bool SchematicDocument::removeSymbolicCard(const QString &id) { return removeById(m_symbolicCards, id); }
void SchematicDocument::clearSymbolicCards() { m_symbolicCards.clear(); }

// Workspace plots
const QList<QJsonObject> &SchematicDocument::workspacePlots() const { return m_workspacePlots; }
void SchematicDocument::setWorkspacePlots(QList<QJsonObject> plots) { m_workspacePlots = std::move(plots); }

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
