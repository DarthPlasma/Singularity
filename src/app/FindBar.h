// The bar under a sheet that finds a text or a number in its cells and
// replaces it. Rows hidden by a filter are not searched.
#pragma once

#include <QWidget>

#include "core/tables.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
class WorksheetWindow;

class FindBar : public QWidget {
    Q_OBJECT
public:
    explicit FindBar(WorksheetWindow* w);
    void open();  // shows it, ready to write
    bool next(bool forward = true);
    void replaceOne();
    int replaceAll();  // how many cells
    void set(const QString& what, const QString& with, bool whole = false, bool matchCase = false);  // for the demo

protected:
    void keyPressEvent(QKeyEvent* e) override;

private:
    WorksheetWindow* w_;
    QLineEdit *what_, *with_;
    QCheckBox *case_, *whole_, *only_;
    QPushButton *one_, *all_;
    QLabel* info_;
    QTimer* later_;
    QList<int> columns_;  // where to search; empty: everywhere

    sing::Search search() const;
    QList<int> columns() const;
    bool nothing() const;  // to look for
    void count(bool always);
};
