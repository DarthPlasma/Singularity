#include "app/ElectrodeDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QVBoxLayout>
#include <cmath>

#include "app/Project.h"
#include "app/Lang.h"
#include "app/Settings.h"

namespace {
double number(const QLineEdit* e) {
    bool ok = false;
    const double v = e->text().trimmed().replace(',', '.').replace(QChar(0x2212), '-').toDouble(&ok);
    return ok && std::isfinite(v) ? v : NAN;
}
QString text(double v, int digits = 10) { return prefs::inSheet(QString::number(v, 'g', digits)); }
}  // namespace

ElectrodeDialog::ElectrodeDialog(const sing::Column& c, int columns, bool change, QWidget* parent)
    : QDialog(parent), column_(c), change_(change) {
    setWindowTitle(change ? tx("Cambia elettrodo di riferimento") : tx("Scegli elettrodo di riferimento"));
    auto* head = new QLabel;
    head->setWordWrap(true);
    const QString what = columns > 1 ? QString(tx("%1 colonne")).arg(columns) : "«" + qs(c.displayName()) + "»";
    head->setText(change ? QString(tx("%1: ricalcola i potenziali sul nuovo elettrodo, partendo dai valori originali.")).arg(what)
                         : QString(tx("%1: contro quale elettrodo sono stati misurati i potenziali?")).arg(what));

    which_ = new QComboBox;
    for (const auto& e : sing::electrodes()) which_->addItem(qs(e.name), qs(e.id));
    which_->addItem(tx("Personalizzato"), "custom");
    name_ = new QLineEdit;
    e0_ = new QLineEdit;
    ph_ = new QLineEdit("0");
    t_ = new QLineEdit("25");
    tUnit_ = new QComboBox;
    tUnit_->addItems({"°C", "K"});
    auto* tl = new QHBoxLayout;
    tl->addWidget(t_, 1);
    tl->addWidget(tUnit_);
    nameLabel_ = new QLabel(tx("Nome:"));
    e0Label_ = new QLabel;
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(change ? tx("Nuovo elettrodo:") : tx("Elettrodo:"), which_);
    form->addRow(nameLabel_, name_);
    form->addRow(e0Label_, e0_);
    form->addRow("pH:", ph_);
    form->addRow(tx("Temperatura:"), tl);
    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setStyleSheet("color:#555");
    info_->setMinimumSize(430, 92);
    info_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &ElectrodeDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(head);
    lay->addLayout(form);
    lay->addWidget(info_);
    lay->addWidget(bb);

    if (c.reference) {
        const sing::Electrode& e = change ? c.reference->shown : c.reference->measured;
        which_->setCurrentIndex(std::max(0, which_->findData(qs(e.id))));
        electrodeChanged();
        name_->setText(qs(e.name));
        e0_->setText(text(e.e0));
        ph_->setText(text(c.reference->pH));
        t_->setText(text(std::round((c.reference->kelvin - 273.15) * 1e6) / 1e6));
    } else {
        electrodeChanged();
    }
    connect(which_, &QComboBox::currentIndexChanged, this, [this] {
        electrodeChanged();
        refresh();
    });
    for (QLineEdit* e : {name_, e0_, ph_, t_}) connect(e, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(tUnit_, &QComboBox::currentIndexChanged, this, [this](int k) {
        // the same temperature in the other unit
        if (const double v = number(t_); std::isfinite(v)) t_->setText(text(std::round((k == 1 ? v + 273.15 : v - 273.15) * 1e6) / 1e6));
        refresh();
    });
    refresh();
}

void ElectrodeDialog::electrodeChanged() {
    const QString id = which_->currentData().toString();
    for (const auto& e : sing::electrodes())
        if (qs(e.id) == id) {
            name_->setText(qs(e.name));
            e0_->setText(text(e.e0));
        }
    if (id == "custom") name_->clear();
    name_->setVisible(id == "custom");
    nameLabel_->setVisible(id == "custom");
    e0_->setEnabled(id != "SHE" && id != "RHE");  // zero by definition
    const bool hydrogen = id == "RHE" || id == "DHE";
    e0Label_->setText(hydrogen ? tx("V contro SHE a pH 0:") : tx("V contro SHE:"));
    e0_->setToolTip(id == "DHE" ? tx("Il DHE sta di solito qualche decina di mV sotto l'RHE, secondo la corrente che lo attraversa: scrivi qui la differenza, se la conosci.")
                                : tx("Il valore dipende un po' dalla fonte: si può correggere."));
}

sing::Electrode ElectrodeDialog::electrode() const {
    return {ss(which_->currentData().toString()), ss(name_->text().trimmed()), number(e0_)};
}
double ElectrodeDialog::pH() const { return number(ph_); }
double ElectrodeDialog::kelvin() const { return number(t_) + (tUnit_->currentIndex() == 0 ? 273.15 : 0); }

QString ElectrodeDialog::problem() const {
    if (name_->text().trimmed().isEmpty()) return tx("Scrivi il nome dell'elettrodo.");
    if (!std::isfinite(number(e0_))) return tx("Il potenziale dell'elettrodo non è un numero.");
    if (!std::isfinite(pH())) return tx("Il pH non è un numero.");
    if (!(kelvin() > 0)) return tx("La temperatura non è valida.");
    return {};
}

void ElectrodeDialog::refresh() {
    if (const QString p = problem(); !p.isEmpty()) {
        info_->setText(p);
        return;
    }
    const sing::Electrode e = electrode();
    QStringList lines;
    const bool ph = e.followsPh() || (change_ && column_.reference && column_.reference->measured.followsPh());
    if (ph) lines << QString(tx("RT·ln10/F = %1 mV per unità di pH")).arg(text(1000 * sing::nernstSlope(kelvin()), 5));
    else lines << tx("pH e temperatura contano solo per RHE e DHE.");
    if (change_ && column_.reference) {
        sing::ReferenceState r = *column_.reference;
        r.shown = e;
        r.pH = pH();
        r.kelvin = kelvin();
        const double s = r.shift().hi;
        lines << QString("E(%1) = E(%2) %3 %4 V").arg(qs(e.name), qs(r.measured.name), s < 0 ? "−" : "+", text(std::fabs(s), 5));
    } else {
        lines << (column_.reference ? QString(tx("La colonna torna prima ai valori originali, quelli della scelta precedente (%1).")).arg(qs(column_.reference->measured.name))
                                    : QString(tx("I valori non cambiano: restano in memoria come originali.")));
    }
    if (std::fabs(kelvin() - 298.15) > 0.01 && !e.followsPh() && e.id != "SHE" && e.id != "custom")
        lines << tx("Il potenziale proposto è a 25 °C: per un'altra temperatura correggilo a mano.");
    info_->setText(lines.join("\n"));
}

void ElectrodeDialog::accept() {
    if (const QString p = problem(); !p.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), p);
        return;
    }
    QDialog::accept();
}
