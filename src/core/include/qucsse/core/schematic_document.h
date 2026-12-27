#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QStringList>

namespace qucsse::core {

struct ComponentInstance {
    QString id;
    QString designator;
    QString symbolId;
    QPointF position;
    int rotationDeg = 0;
    bool mirrorX = false;
    QPointF textOffset;
    QMap<QString, QString> parameters;

    bool showDesignator = true;
    bool showValue = true;
    bool showAnnotation = true;
    QString annotation;
    QString waveformBadge = QStringLiteral("auto"); // auto, none, dc, sine, pulse, pwl

    QString value() const;
    void setValue(const QString &val);
};

struct WireSegment {
    QString id;
    QPointF start;
    QPointF end;
};

struct NetLabel {
    QString id;
    QString name;
    QPointF position;
    QPointF textOffset{14.0, -14.0};
};

struct EmbeddedPlotInstance {
    QString id;
    QPointF position;
    QSizeF size{380.0, 260.0};
    QJsonObject figureJson;
};

enum class CodeBlockPlacement {
    Header,
    Footer,
};

struct CodeBlockInstance {
    QString id;
    QString title = QStringLiteral("SPICE Directives");
    QString kind = QStringLiteral("spice_code"); // "spice_code", "equations", future wrappers
    QString code;
    QMap<QString, QString> wrapperParams;
    QPointF position;
    bool showCode = true;
    bool enabled = true;
    CodeBlockPlacement placement = CodeBlockPlacement::Footer;
    int order = 0;

    bool isEquationsBlock() const { return kind == QStringLiteral("equations"); }
    bool isLcapyBlock() const { return kind == QStringLiteral("lcapy_code"); }
    QString effectiveSpiceCode() const;
};

enum class ComplexFormat {
    Auto,
    Polar,
    Rectangular,
    Both,
    DbAngle,
};

struct ResultTableRow {
    QString label;
    QString expression;
    QString unit;
    ComplexFormat complexFormat = ComplexFormat::Auto;
};

struct ResultTableInstance {
    QString id;
    QString title = QStringLiteral("Calculations");
    QPointF position;
    QSizeF size{340.0, 170.0};
    QString defaultAnalysis; // "", "ac", "tran", "dc", "op", or exact plotName
    ComplexFormat complexFormat = ComplexFormat::Polar;
    int precision = 4;
    int maxSweepRows = 8;
    QList<ResultTableRow> rows;
};

struct SymbolicCardInstance {
    QString id;
    QString title = QStringLiteral("Symbolic Result");
    // Supported types:
    //   Legacy static: "impedance", "script", "diagram"
    //   Dynamic live display: "live_show", "live_draw", "live_vars"
    //   User TeX block: "tex_block"
    QString analysisType = QStringLiteral("impedance");
    QString nodePos;
    QString nodeNeg = QStringLiteral("0");
    QString inPos;
    QString inNeg = QStringLiteral("0");
    bool symbolicValues = true;
    bool removePortSources = true;
    QString omegaValue;
    QString omegaUnit = QStringLiteral("rad/s");
    QString summaryText;
    QString latex;

    // Live Display & TeX Block fields
    QString targetFilter;  // For live_draw (title/index/var) or live_show (label filter)
    QString variablesText; // For live_vars (newline/comma-separated vars or Label = expr)
    QString texCode;       // For tex_block (user-authored TeX/LaTeX code)
    bool texAdvancedMode = false; // For tex_block: enable custom preamble editing
    QString texPreamble;          // For tex_block: custom LaTeX preamble lines
    bool showFrame = true; // Render header bar & border around card
    ComplexFormat complexFormat = ComplexFormat::Both;
    int precision = 4;

    QString cachedSvg;     // Precompiled SVG (persisted compressed as cachedSvgZ in .qse.json)
    QString cachedSvgHash; // SHA-256 of source when cachedSvg was compiled
    QString runtimeStatus; // Runtime-only error/status note (not written to .qse.json)
    QPointF position;

    bool isLiveDisplay() const {
        return analysisType == QStringLiteral("live_show") ||
               analysisType == QStringLiteral("live_draw") ||
               analysisType == QStringLiteral("live_vars");
    }
    bool isTexBlock() const { return analysisType == QStringLiteral("tex_block"); }
    QString computeSourceHash() const;
    bool hasFreshCachedSvg() const;
};

class SchematicDocument {
public:
    explicit SchematicDocument(QString title = QStringLiteral("Untitled Circuit"));

    const QString &title() const;
    void setTitle(const QString &title);

    const QString &filePath() const;
    void setFilePath(const QString &filePath);

    int gridStep() const;
    void setGridStep(int step);

    const QString &simulationEngine() const;
    void setSimulationEngine(const QString &engineId);

    const QString &notebookPath() const;
    void setNotebookPath(const QString &path);

    const QList<ComponentInstance> &components() const;
    ComponentInstance *findComponent(const QString &id);
    const ComponentInstance *findComponent(const QString &id) const;
    void addComponent(ComponentInstance component);
    bool removeComponent(const QString &id);
    void clearComponents();

    const QList<WireSegment> &wires() const;
    WireSegment *findWire(const QString &id);
    const WireSegment *findWire(const QString &id) const;
    void addWire(WireSegment wire);
    bool removeWire(const QString &id);
    void clearWires();

    const QList<NetLabel> &labels() const;
    NetLabel *findLabel(const QString &id);
    const NetLabel *findLabel(const QString &id) const;
    void addLabel(NetLabel label);
    bool removeLabel(const QString &id);
    void clearLabels();

    const QStringList &spiceDirectives() const;
    void setSpiceDirectives(const QStringList &directives);
    void addSpiceDirective(const QString &directive);
    void clearSpiceDirectives();

    const QList<CodeBlockInstance> &codeBlocks() const;
    CodeBlockInstance *findCodeBlock(const QString &id);
    const CodeBlockInstance *findCodeBlock(const QString &id) const;
    void addCodeBlock(CodeBlockInstance block);
    bool removeCodeBlock(const QString &id);
    void clearCodeBlocks();

    const QList<EmbeddedPlotInstance> &embeddedPlots() const;
    EmbeddedPlotInstance *findEmbeddedPlot(const QString &id);
    const EmbeddedPlotInstance *findEmbeddedPlot(const QString &id) const;
    void addEmbeddedPlot(EmbeddedPlotInstance plot);
    bool removeEmbeddedPlot(const QString &id);
    void clearEmbeddedPlots();

    const QList<ResultTableInstance> &resultTables() const;
    ResultTableInstance *findResultTable(const QString &id);
    const ResultTableInstance *findResultTable(const QString &id) const;
    void addResultTable(ResultTableInstance table);
    bool removeResultTable(const QString &id);
    void clearResultTables();

    const QList<SymbolicCardInstance> &symbolicCards() const;
    SymbolicCardInstance *findSymbolicCard(const QString &id);
    const SymbolicCardInstance *findSymbolicCard(const QString &id) const;
    void addSymbolicCard(SymbolicCardInstance card);
    bool removeSymbolicCard(const QString &id);
    void clearSymbolicCards();

    const QList<QJsonObject> &workspacePlots() const;
    void setWorkspacePlots(QList<QJsonObject> plots);

    QString nextDesignator(const QString &prefix) const;
    static QString generateId(const QString &prefix = QStringLiteral("item"));

    static SchematicDocument createStarterRcFilter();

private:
    QString m_title;
    QString m_filePath;
    int m_gridStep = 20;
    QString m_simulationEngine = QStringLiteral("ngspice");
    QString m_notebookPath;
    QList<ComponentInstance> m_components;
    QList<WireSegment> m_wires;
    QList<NetLabel> m_labels;
    QStringList m_spiceDirectives;
    QList<CodeBlockInstance> m_codeBlocks;
    QList<EmbeddedPlotInstance> m_embeddedPlots;
    QList<ResultTableInstance> m_resultTables;
    QList<SymbolicCardInstance> m_symbolicCards;
    QList<QJsonObject> m_workspacePlots;
};

} // namespace qucsse::core
