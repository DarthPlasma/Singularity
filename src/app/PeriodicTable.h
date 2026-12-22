// Periodic table: atomic numbers and weights, coloured by kind of element,
// with the state at 25 °C; and the molar mass of a formula.
#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;

class ElementGrid : public QWidget {
    Q_OBJECT
public:
    explicit ElementGrid(QWidget* parent = nullptr);
    QRectF cell(int z) const;
    int elementAt(QPointF p) const;  // atomic number, 0: none
    void mark(const QList<int>& z);  // the ones of the formula
    QSize sizeHint() const override { return {18 * 56, 580}; }

signals:
    void hovered(int z);
    void chosen(int z);  // double click

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    int now_ = 0;
    QList<int> marked_;
};

class PeriodicTable : public QDialog {
    Q_OBJECT
public:
    explicit PeriodicTable(QWidget* parent = nullptr);
    void type(const QString& t);  // in the field of the formula, at the cursor
    QString formula() const;
    QString result() const;
    void tell(const QString& t);  // below the mass, until the formula changes

signals:
    void constantAsked(const QString& name, double mass);  // g/mol

private:
    ElementGrid* grid_;
    QLabel *info_, *mass_, *parts_, *told_;
    QPushButton* add_;
    QLineEdit* formula_;
    void showElement(int z);
    void showMass();
};
