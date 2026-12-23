// Project: worksheets, graphs and analyses, undo per worksheet, .sgp JSON files.
#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <map>
#include <set>
#include <memory>
#include <vector>

#include "app/GraphSpec.h"
#include "app/LayoutSpec.h"
#include "app/PlotWidget.h"
#include "chrom/chrom.h"
#include "core/worksheet.h"

// An impedance, voltammetry or chromatography analysis: its choices, as its window gives them.
struct AnalysisSpec {
    quint64 id = 0;
    QString kind;  // "eis", "volt", "chrom", "chromtable"
    QString name;
    QJsonObject state;
};

// The look of a graph or the arrangement of a layout, to be used again; also a .gsd file.
struct PresetSpec {
    quint64 id = 0;
    QString kind;  // "graph", "layout"
    QString name;
    QJsonObject data;
};

struct NoteSpec {
    quint64 id = 0;
    QString name, text;
};

// A Python script, see Script.h.
struct ScriptSpec {
    quint64 id = 0;
    QString name, text;
    bool trusted = false;  // written here, or run already: not saved, a file that arrives has to be asked about
};

// Calibration lines of a method, used by the chromatographies of the project.
struct CalibrationSpec {
    quint64 id = 0;
    QString name;
    sing::chrom::Calibration data;
};
QJsonObject toJson(const CalibrationSpec& c);
CalibrationSpec calibrationFromJson(const QJsonObject& o);

class Project : public QObject {
    Q_OBJECT
public:
    explicit Project(QObject* parent = nullptr);

    std::vector<std::shared_ptr<sing::Worksheet>> sheets;
    std::vector<std::shared_ptr<GraphSpec>> graphs;
    std::vector<std::shared_ptr<AnalysisSpec>> analyses;
    std::vector<CalibrationSpec> calibrations;
    std::vector<std::shared_ptr<LayoutSpec>> layouts;
    std::vector<std::shared_ptr<PresetSpec>> presets;
    std::vector<std::shared_ptr<NoteSpec>> notes;
    std::vector<std::shared_ptr<ScriptSpec>> scripts;
    QString filePath;
    QJsonObject reportChoices;  // of the report in PDF, see PdfReport.h

    sing::Worksheet* sheet(quint64 id) const;  // the constants sheet too
    // The constants sheet: name, value, unit; always there, three fixed columns.
    sing::Worksheet* constantsSheet() const { return constants_.get(); }
    bool isConstants(quint64 id) const { return constants_->id == id; }
    const sing::ConstantTable& constants() const { return *table_; }
    // A new row of it. A name already there keeps its value.
    enum class Added { Yes, Same, Other, Refused };  // Other: there, with another value
    Added addConstant(const QString& name, double value, const QString& unit);
    GraphSpec* graph(quint64 id) const;
    AnalysisSpec* analysis(quint64 id) const;
    const CalibrationSpec* calibration(quint64 id) const;
    void setCalibrations(std::vector<CalibrationSpec> c);
    sing::Worksheet* addSheet(const QString& baseName = "Foglio");
    GraphSpec* addGraph(const QString& baseName = "Grafico");
    AnalysisSpec* addAnalysis(const QString& kind, const QString& baseName);
    void removeAnalysis(quint64 id);
    LayoutSpec* layout(quint64 id) const;
    PresetSpec* preset(quint64 id) const;
    NoteSpec* note(quint64 id) const;
    ScriptSpec* script(quint64 id) const;
    LayoutSpec* addLayout();
    PresetSpec* addPreset(const QString& kind, const QString& name, const QJsonObject& data);
    NoteSpec* addNote();
    ScriptSpec* addScript(const QString& name = {}, const QString& text = {});
    void removeLayout(quint64 id);
    void removePreset(quint64 id);
    void removeNote(quint64 id);
    void removeScript(quint64 id);
    QVector<QRectF> layoutPlaces(const LayoutSpec& l) const;  // of its graphs, on the page
    void placeAll(LayoutSpec& l) const;                       // free ones still without a place get theirs
    void removeSheet(quint64 id);
    void removeGraph(quint64 id);
    QString uniqueName(const QString& base) const;
    bool rename(quint64 id, const QString& name);  // anything of the tree

    // Editing a worksheet: snapshot before, recalc + notify after.
    void beginEdit(quint64 sheetId);
    void endEdit(quint64 sheetId);
    bool undo(quint64 sheetId);
    bool redo(quint64 sheetId);
    bool canUndo(quint64 sheetId) const;
    bool canRedo(quint64 sheetId) const;

    // Undo of a graph: its look, series, intervals, cursors and size, not its
    // name. Every notifyGraph() is a step; graphEdited() too, but edits by hand
    // that follow at once (wheel, window pulled) are a single one.
    void notifyGraph(quint64 id);
    void graphEdited(quint64 id);
    // Points of its curves left out of graphs and analyses, or taken in again:
    // cells of the sheets, but a step to undo here too.
    void maskPoints(quint64 id, const QVector<PlotWidget::Pick>& points, bool on);
    void trackGraph(quint64 id, bool again = false);  // from now on; again: what it is now is the start
    void holdGraph(quint64 id);                       // until released everything is one step: a drag, a dialog
    void releaseGraph(quint64 id);
    bool undoGraph(quint64 id);
    bool redoGraph(quint64 id);
    void notifyLayout(quint64 id);
    void setModified(bool m = true);
    bool isModified() const { return modified_; }
    quint64 revision() const { return revision_; }  // grows at every change

    // Data of a series bound to columns (for PlotWidget).
    bool seriesData(const SeriesSpec& s, PlotWidget::Data& d) const;
    // What an axis mixes, a line each: "Asse Y: unità diverse (mA, A)". The
    // numbers are drawn as they are in the sheets, without converting them.
    QStringList mixedUnits(const GraphSpec& g) const;

    bool save(const QString& path, QString* err);
    bool writeTo(const QString& path, QString* err) const;  // a copy: path and modified flag untouched
    bool load(const QString& path, QString* err);
    void clear();

signals:
    void sheetChanged(quint64 id);
    void graphChanged(quint64 id);
    void graphDrawn(quint64 id);  // changed by hand in its own window: zoom, cursors, size
    void layoutChanged(quint64 id);
    void structureChanged();
    void calibrationsChanged();
    void notice(const QString& text);
    void conflict(const QString& text);  // a name was refused: to be shown in a box
    void aboutToWrite() const;  // open analysis windows put their state in the project
    void modifiedChanged(bool);

private:
    bool modified_ = false;
    quint64 revision_ = 0;
    std::shared_ptr<sing::Worksheet> constants_;
    std::shared_ptr<sing::ConstantTable> table_ = std::make_shared<sing::ConstantTable>();
    void newConstants();
    std::set<std::string> columnNames() const;
    void checkConstantNames(const sing::Worksheet& before);  // puts back the names that collide
    // Constants renamed since then: the formulas that use them follow.
    void followConstants(const sing::ConstantTable& before);
    void columnsChanged();
    void constantsChanged();  // table read again, sheets that use it recalculated
    std::map<quint64, std::vector<sing::Worksheet>> undo_, redo_;
    struct GraphHistory {
        GraphSpec now;  // as it was at the last step
        struct Mask {
            quint64 sheet, column;
            std::set<size_t> before, after;
        };
        struct Step {
            GraphSpec graph;
            std::vector<Mask> masks;  // not empty: only the points left out changed
        };
        std::vector<Step> undo, redo;
        int held = 0;
        bool merging = false;  // the last step was an edit by hand, still going on
        QElapsedTimer last;
    };
    std::map<quint64, GraphHistory> graphHistory_;
    void recordGraph(quint64 id, bool byHand);
    bool stepGraph(quint64 id, bool back);
};

QString qs(const std::string& s);
std::string ss(const QString& s);
