// Reference electrode of a column of potentials: what it was measured against
// ("scegli") or what to write it against ("cambia").
#pragma once

#include <QDialog>

#include "core/worksheet.h"

class QComboBox;
class QLabel;
class QLineEdit;

class ElectrodeDialog : public QDialog {
    Q_OBJECT
public:
    ElectrodeDialog(const sing::Column& c, int columns, bool change, QWidget* parent = nullptr);
    sing::Electrode electrode() const;
    double pH() const;
    double kelvin() const;
    void accept() override;

private:
    const sing::Column& column_;
    bool change_;
    QComboBox *which_, *tUnit_;
    QLineEdit *name_, *e0_, *ph_, *t_;
    QLabel *e0Label_, *nameLabel_, *info_;

    void electrodeChanged();
    void refresh();
    QString problem() const;
};
