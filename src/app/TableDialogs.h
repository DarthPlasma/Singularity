// The windows of filters, joins and pivot tables; the work is in core/tables.
#pragma once

#include <QDialog>
#include <optional>

#include "app/Project.h"
#include "core/tables.h"

class MainWindow;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QRadioButton;

class FilterDialog : public QDialog {
    Q_OBJECT
public:
    FilterDialog(const sing::Worksheet& w, int column, QWidget* parent = nullptr);
    std::optional<sing::Filter> filter() const { return filter_; }  // after OK; none: taken away
    void setCondition(sing::Filter::Op op, const QString& a, const QString& b = {});  // for the demo
    void accept() override;

private:
    sing::Worksheet w_;  // to say how many rows pass
    int column_;
    std::optional<sing::Filter> filter_;
    QRadioButton *byCondition_, *byValue_;
    QComboBox* op_;
    QLineEdit *a_, *b_;
    QLabel *and_, *info_;
    QListWidget* values_;

    bool read(sing::Filter& f, QString* err) const;
    void refresh();
};

class JoinDialog : public QDialog {
    Q_OBJECT
public:
    JoinDialog(Project* p, quint64 sheet, QWidget* parent = nullptr);
    void choose(int side, quint64 sheet, int key);
    void setTolerance(const QString& t);
    quint64 result() const { return result_; }  // the new sheet, after OK
    void accept() override;

private:
    Project* project_;
    quint64 result_ = 0;
    struct Side {
        QComboBox *sheet, *key;
        QListWidget* columns;
    } side_[2];
    QComboBox* keep_;
    QLineEdit* tolerance_;
    QLabel* unit_;

    void fill(int side);
    void keyChanged();
};

class PivotDialog : public QDialog {
    Q_OBJECT
public:
    PivotDialog(Project* p, quint64 sheet, QWidget* parent = nullptr);
    void set(const sing::Pivot& how);  // for the demo
    quint64 result() const { return result_; }
    size_t skipped() const { return skipped_; }
    void accept() override;

private:
    Project* project_;
    quint64 result_ = 0;
    size_t skipped_ = 0;
    QComboBox *sheet_, *row_, *row2_, *column_;
    QListWidget* values_;
    std::vector<QCheckBox*> stats_;  // as sing::Stat

    void fill();
};

namespace tables {
// New sheets, opened nowhere. Throw std::invalid_argument with a message for the user.
quint64 join(Project* p, quint64 a, int keyA, quint64 b, int keyB, const sing::Join& how);
quint64 pivot(Project* p, quint64 sheet, const sing::Pivot& how, size_t* skipped = nullptr);
quint64 copyVisible(Project* p, quint64 sheet);
void joinAsking(MainWindow& mw);
void pivotAsking(MainWindow& mw);
}  // namespace tables
