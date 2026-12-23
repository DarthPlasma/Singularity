// What a window of the project's analyses (impedance, voltammetry) can do
// beside being a widget: give its choices and take them back, so that the
// analysis lives in the project and not only while its window is open.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QPair>
#include <functional>
#include <limits>

class Picture;

// A number found by an analysis, for the table that compares many of them.
struct AnalysisResult {
    QString name, unit;
    double value;
    double error = std::numeric_limits<double>::quiet_NaN();
    QString of = {};  // the peak it belongs to, when there are many
};

class AnalysisView {
public:
    virtual ~AnalysisView() = default;
    virtual QJsonObject state() = 0;
    virtual void restore(const QJsonObject& s) = 0;
    // The calculation with the choices of now, without boxes and records.
    // False: err says why, empty if progress stopped it. True: err may hold a warning.
    virtual bool run(const std::function<bool(int, int)>& /*progress*/, QString* /*err*/) { return false; }
    virtual QVector<AnalysisResult> results() const { return {}; }  // empty: none yet
    virtual QVector<QPair<QString, Picture*>> pictures() const { return {}; }  // the most telling first
};
