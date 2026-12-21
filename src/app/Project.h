// Project: worksheets and graphs, undo per worksheet, .sgp JSON files.
#pragma once

#include <QObject>
#include <QString>
#include <map>
#include <memory>
#include <vector>

#include "app/GraphSpec.h"
#include "app/PlotWidget.h"
#include "core/worksheet.h"

class Project : public QObject {
    Q_OBJECT
public:
    explicit Project(QObject* parent = nullptr) : QObject(parent) {}

    std::vector<std::shared_ptr<sing::Worksheet>> sheets;
    std::vector<std::shared_ptr<GraphSpec>> graphs;
    QString filePath;

    sing::Worksheet* sheet(quint64 id) const;
    GraphSpec* graph(quint64 id) const;
    sing::Worksheet* addSheet(const QString& baseName = "Foglio");
    GraphSpec* addGraph(const QString& baseName = "Grafico");
    void removeSheet(quint64 id);
    void removeGraph(quint64 id);
    QString uniqueName(const QString& base) const;
    bool rename(quint64 id, const QString& name);  // sheet or graph

    // Editing a worksheet: snapshot before, recalc + notify after.
    void beginEdit(quint64 sheetId);
    void endEdit(quint64 sheetId);
    bool undo(quint64 sheetId);
    bool redo(quint64 sheetId);
    bool canUndo(quint64 sheetId) const;
    bool canRedo(quint64 sheetId) const;

    void notifyGraph(quint64 id);
    void setModified(bool m = true);
    bool isModified() const { return modified_; }

    // Data of a series bound to columns (for PlotWidget).
    bool seriesData(const SeriesSpec& s, PlotWidget::Data& d) const;

    bool save(const QString& path, QString* err);
    bool writeTo(const QString& path, QString* err) const;  // a copy: path and modified flag untouched
    bool load(const QString& path, QString* err);
    void clear();

signals:
    void sheetChanged(quint64 id);
    void graphChanged(quint64 id);
    void structureChanged();
    void modifiedChanged(bool);

private:
    bool modified_ = false;
    std::map<quint64, std::vector<sing::Worksheet>> undo_, redo_;
};

QString qs(const std::string& s);
std::string ss(const QString& s);
