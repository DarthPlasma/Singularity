// What a colour map is made of: three columns, or a table with a column for
// each value of Y.
#pragma once

#include <QDialog>

#include "app/GraphSpec.h"
#include "core/worksheet.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QStackedWidget;

class MapDialog : public QDialog {
    Q_OBJECT
public:
    MapDialog(const sing::Worksheet& w, const QList<int>& selected, QWidget* parent = nullptr);
    void accept() override;
    // A layer with the map alone.
    LayerSpec layer() const;

private:
    const sing::Worksheet& w_;
    QComboBox *kind_, *x_, *y_, *z_;
    QStackedWidget* pages_;
    QListWidget* columns_;
    QLineEdit *values_, *title_, *colors_;
    QSpinBox* contours_;
    bool byHand_ = false;  // the values of Y were written

    QList<int> checked() const;
    void guess();
    std::vector<double> written(bool* ok) const;
};
