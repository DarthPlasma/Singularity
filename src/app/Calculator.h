// Scientific calculator: the formulas of the sheets, with their functions,
// units and the constants of the project, on one line at a time.
#pragma once

#include <QDialog>

#include "core/expr.h"

class Project;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class Calculator : public QDialog {
    Q_OBJECT
public:
    Calculator(Project* p, QWidget* parent = nullptr);

    // The result of a line, or why there is none. "ans" is the last result.
    QString result(const QString& line, bool* ok = nullptr);
    void press(const QString& key);  // as the button with that text
    QString line() const;
    QString shown() const;

private:
    Project* project_;
    QLineEdit* line_;
    QLabel* result_;
    QListWidget* history_;
    QPushButton* angle_;
    QLabel* memoryMark_;
    bool degrees_ = false;
    bool fresh_ = false;  // just calculated: a number starts again, an operator goes on
    sing::Value ans_ = sing::Value::number(0), memory_ = sing::Value::number(0);
    sing::Value last_;  // of the line shown

    bool evaluate(const QString& line, sing::Value& v, QString& err);
    void insert(const QString& t, int back = 0);
    void equals();
    void live();
};
