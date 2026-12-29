#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace qucsse::core {

enum class NotebookCellType {
    Code,
    Markdown,
    Raw,
};

struct NotebookOutput {
    // Standard Jupyter nbformat v4 output_type:
    //   "stream", "display_data", "execute_result", "error"
    QString outputType = QStringLiteral("stream");

    // For outputType == "stream"
    QString streamName = QStringLiteral("stdout"); // "stdout" or "stderr"
    QString text;

    // For outputType == "display_data" or "execute_result"
    // MIME key -> UTF-8 string (or base64 string for binary PNG)
    QMap<QString, QString> mimeData;
    QJsonObject metadata;
    int executionCount = -1;

    // For outputType == "error"
    QString errorName;
    QString errorValue;
    QStringList traceback;
};

struct NotebookCell {
    QString id;
    NotebookCellType cellType = NotebookCellType::Code;
    QString source;
    int executionCount = -1; // -1 means null / not executed yet
    QList<NotebookOutput> outputs;
    QJsonObject metadata;

    static QString generateId() {
        return QUuid::createUuid().toString(QUuid::Id128).left(12);
    }
};

struct NotebookDocument {
    int nbformat = 4;
    int nbformatMinor = 5;
    QJsonObject metadata;
    QList<NotebookCell> cells;

    static NotebookDocument createDefault(const QString &circuitTitle = QString()) {
        NotebookDocument doc;

        QJsonObject kernelspec;
        kernelspec.insert(QStringLiteral("display_name"),
                          QStringLiteral("Qucs-SE Python (qucsse_py)"));
        kernelspec.insert(QStringLiteral("language"), QStringLiteral("python"));
        kernelspec.insert(QStringLiteral("name"), QStringLiteral("qucsse-python"));

        QJsonObject langInfo;
        langInfo.insert(QStringLiteral("name"), QStringLiteral("python"));
        langInfo.insert(QStringLiteral("file_extension"), QStringLiteral(".py"));
        langInfo.insert(QStringLiteral("mimetype"), QStringLiteral("text/x-python"));

        doc.metadata.insert(QStringLiteral("kernelspec"), kernelspec);
        doc.metadata.insert(QStringLiteral("language_info"), langInfo);

        NotebookCell intro;
        intro.id = NotebookCell::generateId();
        intro.cellType = NotebookCellType::Markdown;
        const QString title = circuitTitle.trimmed().isEmpty()
                                  ? QStringLiteral("Qucs-SE Circuit Analysis Notebook")
                                  : QStringLiteral("%1 — Analysis Notebook").arg(circuitTitle);
        intro.source = QStringLiteral(
                           "# %1\n\n"
                           "Live objects pre-injected from the active schematic:\n"
                           "- `sch` — active schematic model (`sch['R1']`, components, parameters, nets)\n"
                           "- `sim` — latest NGSpice simulation dataset (`sim.ac`, `sim.tran`, `sim.measurements`)\n"
                           "- `cct`, `cct_sym` — lazy Lcapy circuits (numeric & symbolic)\n"
                           "- `get_param('R1')` / `set_param('R1', '2.2k')` — read & undoably edit parameters\n"
                           "- `run_sim(overrides={'R1': '2.2k'})` — headless NGSpice parametric sweep\n"
                           "- `push_display(title, expr)` / `push_table(title, rows)` / `push_plot(title, x, ys)` — send results to canvas")
                           .arg(title);
        doc.cells.push_back(std::move(intro));

        NotebookCell code;
        code.id = NotebookCell::generateId();
        code.cellType = NotebookCellType::Code;
        code.source = QStringLiteral(
            "# Inspect the active schematic and latest simulation\n"
            "print('Circuit:', sch.title if sch else '(none)')\n"
            "if sch:\n"
            "    for c in sch.components:\n"
            "        if not c.is_ground:\n"
            "            print(f'  {c.designator}: {c.value}')\n");
        doc.cells.push_back(std::move(code));
        return doc;
    }
};

} // namespace qucsse::core
