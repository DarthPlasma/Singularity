#include "app/Presets.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>

#include "app/Lang.h"
#include "app/Project.h"

namespace presets {

void fillMenu(QMenu& m, Project* p, const QString& kind, QWidget* parent, std::function<QJsonObject()> take,
              std::function<void(const QJsonObject&)> apply) {
    m.addAction(tx("Salva preset di progetto…"), parent, [=] {
        bool ok = false;
        const QString name = QInputDialog::getText(parent, tx("Salva preset di progetto"), tx("Nome del preset:"), QLineEdit::Normal,
                                                   p->uniqueName(kind == "graph" ? tx("Preset grafico") : tx("Preset layout")), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        for (const auto& s : p->presets)
            if (s->name == name && s->kind == kind) {
                if (QMessageBox::question(parent, tx("Salva preset di progetto"), QString(tx("«%1» esiste già. Vuoi sostituirlo?")).arg(name)) != QMessageBox::Yes) return;
                s->data = take();
                p->setModified();
                return;
            }
        p->addPreset(kind, name, take());
    });
    QMenu* sub = m.addMenu(tx("Applica preset"));
    for (const auto& s : p->presets)
        if (s->kind == kind) sub->addAction(QString(s->name).replace('&', "&&"), parent, [apply, data = s->data] { apply(data); });
    if (sub->isEmpty()) sub->addAction(tx("Nessun preset nel progetto"))->setEnabled(false);
    sub->addSeparator();
    sub->addAction(tx("Importa preset (.gsd)…"), parent, [=] { importFiles(p, parent); });
}

bool write(const QString& path, const PresetSpec& s, QString* err) {
    const QJsonObject root{{"format", "singularity-preset"}, {"version", 1}, {"kind", s.kind}, {"name", s.name}, {"data", s.data}};
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(root).toJson()) < 0 || !f.commit()) {
        if (err) *err = tx("Impossibile scrivere ") + path;
        return false;
    }
    return true;
}

bool read(const QString& path, PresetSpec& s, QString* err) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = tx("Impossibile aprire ") + path;
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    s.kind = o["kind"].toString();
    s.name = o["name"].toString().trimmed();
    s.data = o["data"].toObject();
    if (o["format"].toString() != "singularity-preset" || (s.kind != "graph" && s.kind != "layout") || s.data.isEmpty()) {
        if (err) *err = QString(tx("«%1» non è un preset di Singularity.")).arg(QFileInfo(path).fileName());
        return false;
    }
    if (s.name.isEmpty()) s.name = QFileInfo(path).completeBaseName();
    return true;
}

bool importFile(Project* p, const QString& path, QWidget* parent) {
    PresetSpec s;
    QString err;
    if (!read(path, s, &err)) {
        QMessageBox::warning(parent, tx("Importa preset"), err);
        return false;
    }
    p->addPreset(s.kind, s.name, s.data);
    return true;
}

void importFiles(Project* p, QWidget* parent) {
    QSettings st;
    const QStringList paths = QFileDialog::getOpenFileNames(parent, tx("Importa preset"), st.value("presetDir").toString(), tx("Preset di Singularity (*.gsd)"));
    if (paths.isEmpty()) return;
    st.setValue("presetDir", QFileInfo(paths.first()).absolutePath());
    for (const QString& f : paths) importFile(p, f, parent);
}

void exportFile(const PresetSpec& s, QWidget* parent) {
    QSettings st;
    QString file = s.name;
    file.replace(QRegularExpression("[/\\\\:*?\"<>|]"), "_");
    QString path = QFileDialog::getSaveFileName(parent, tx("Esporta preset"), st.value("presetDir").toString() + "/" + file + ".gsd", tx("Preset di Singularity (*.gsd)"));
    if (path.isEmpty()) return;
    if (!path.endsWith(".gsd", Qt::CaseInsensitive)) {
        path += ".gsd";
        if (QFileInfo::exists(path) &&
            QMessageBox::question(parent, tx("Esporta preset"), QString(tx("«%1» esiste già. Vuoi sostituirlo?")).arg(QFileInfo(path).fileName())) != QMessageBox::Yes)
            return;
    }
    st.setValue("presetDir", QFileInfo(path).absolutePath());
    QString err;
    if (!write(path, s, &err)) QMessageBox::warning(parent, tx("Esporta preset"), err);
}

}  // namespace presets
