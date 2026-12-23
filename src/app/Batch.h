// The same analysis on many sheets, and a table with a row for each analysis.
#pragma once

#include <QDialog>
#include <QMap>
#include <QVector>

#include "app/Project.h"

class MainWindow;
class QCheckBox;
class QComboBox;
class QTreeWidget;

namespace batch {

// Has a result, and can be repeated elsewhere.
bool hasResult(const Project& p, const AnalysisSpec& a);

// The columns of another sheet that take the place of those of an analysis.
struct Match {
    bool ok = false;
    bool sure = false;  // same places, and same names or same number of columns
    QString why;        // not ok
    QMap<QString, int> columns;  // key of the state -> column
};
Match match(const Project& p, const AnalysisSpec& a, const sing::Worksheet& to);

struct Outcome {
    QVector<quint64> analyses;       // the new ones
    QMap<quint64, QString> notes;    // by analysis: what is to be checked
    bool stopped = false;
};
// fresh: the start values of a fit are estimated on each sheet.
Outcome repeat(MainWindow& mw, quint64 source, const QVector<quint64>& sheets, bool fresh);
// A new sheet; nullptr if none has a result.
sing::Worksheet* summary(MainWindow& mw, const QVector<quint64>& analyses, const QMap<quint64, QString>& notes = {});

// The number that changes from a name to the next ("25 C", "50 C"); empty: none.
std::vector<double> numbersIn(const QStringList& names);

void repeatAsking(MainWindow& mw, quint64 source = 0);
void summaryAsking(MainWindow& mw);

class RepeatDialog : public QDialog {
    Q_OBJECT
public:
    RepeatDialog(const Project& p, quint64 source, QWidget* parent = nullptr);
    quint64 source() const;
    QVector<quint64> sheets() const;
    bool fresh() const;

private:
    const Project& p_;
    QComboBox* source_;
    QTreeWidget* list_;
    QCheckBox* fresh_;
    void fill();
};

class SummaryDialog : public QDialog {
    Q_OBJECT
public:
    explicit SummaryDialog(const Project& p, QWidget* parent = nullptr);
    QVector<quint64> analyses() const;

private:
    const Project& p_;
    QComboBox* kind_;
    QTreeWidget* list_;
    void fill();
};

}  // namespace batch
