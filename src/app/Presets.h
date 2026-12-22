// The presets of the project (look of a graph, arrangement of a layout): the
// entries of the right-click menus and the .gsd files.
#pragma once

#include <QJsonObject>
#include <QStringList>
#include <functional>

class Project;
class QMenu;
class QWidget;
struct PresetSpec;

namespace presets {

// "Salva preset di progetto…" and "Applica preset" with the ones of that kind.
void fillMenu(QMenu& m, Project* p, const QString& kind, QWidget* parent, std::function<QJsonObject()> take,
              std::function<void(const QJsonObject&)> apply);

bool write(const QString& path, const PresetSpec& s, QString* err);
bool read(const QString& path, PresetSpec& s, QString* err);  // id 0
bool importFile(Project* p, const QString& path, QWidget* parent);
void importFiles(Project* p, QWidget* parent);  // asks which
void exportFile(const PresetSpec& s, QWidget* parent);

}  // namespace presets
