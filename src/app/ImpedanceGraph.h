// Several impedance spectra on one graph of the project: Nyquist, Bode or
// both, with the curves of their fits and an equivalent circuit in a box.
#pragma once

#include <QCheckBox>
#include <QDialog>
#include <QVector>
#include <complex>
#include <optional>
#include <vector>

#include "app/GraphSpec.h"
#include "core/worksheet.h"

class CircuitEditor;
class GraphWindow;
class MainWindow;
class Project;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QTreeWidget;

namespace impedance {

// A spectrum read from three columns, in Hz and Ω, with Z'' < 0 when capacitive.
struct Data {
    std::vector<double> f;
    std::vector<std::complex<double>> z;
    bool negated = false;  // the column held -Z''
    QString converted;     // " kΩ → Ω;"
    QString error;         // not empty: no data
};
// sign: 0 found by itself, 1 the column is Z'', 2 it is -Z''. Rows left out are skipped.
Data read(const sing::Worksheet& w, int fCol, int reCol, int imCol, int sign);
QString key(const Data& d);  // tells whether a saved fit belongs to these data

struct Spectrum {
    QString name, from;  // in the legend; where it comes from
    Data data;           // empty: only the curve of a simulation
    QString circuit;     // of its analysis
    std::vector<double> fitF;  // the curve of the fit or of the simulation
    std::vector<std::complex<double>> fitZ;
    bool analysis = false;
};
// The analyses first, then the spectra of the sheets that no analysis uses.
QVector<Spectrum> spectra(const Project& p);

enum class Kind { Nyquist, Bode, Both };
// Writes the numbers in a new sheet and draws them; circuit: empty for none.
GraphWindow* draw(MainWindow& mw, const QVector<Spectrum>& s, Kind kind, bool fits, const QString& circuit);

class SpectraDialog : public QDialog {
    Q_OBJECT
public:
    SpectraDialog(const Project& p, QWidget* parent = nullptr);
    QVector<Spectrum> chosen() const;  // with the names as edited
    Kind kind() const;
    bool fits() const;
    QString circuit() const;

private:
    QVector<Spectrum> all_;
    QTreeWidget* list_;
    QComboBox *kind_, *circuit_;
    QCheckBox* fits_;
};

// The circuit in the box of a graph: drawn, typed or taken from an analysis.
class CircuitBoxDialog : public QDialog {
    Q_OBJECT
public:
    CircuitBoxDialog(const LayerSpec& layer, const Project& p, QWidget* parent = nullptr);
    void apply(LayerSpec& layer) const;
    void accept() override;

private:
    QCheckBox *show_, *frame_;
    QLineEdit* text_;
    CircuitEditor* editor_;
    QDoubleSpinBox* width_;
};

}  // namespace impedance
