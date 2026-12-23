// Impostazioni › Tema: light, dark or as the system. The pages of graphs,
// layouts and reports stay white: what is on the screen is what is printed.
//
// The colours in the sources are those of the light theme. Those of texts and
// style sheets of the widgets become the dark ones by themselves (and back);
// what is painted by hand asks tint().
#pragma once

#include <QColor>
#include <QObject>
#include <QString>

class QApplication;

namespace theme {

enum class Mode { System, Light, Dark };

void install(QApplication& app, bool plain);  // plain: light and not from the settings, for the pictures
Mode mode();
void setMode(Mode m, bool remember = true);
bool dark();  // what is shown now

QColor tint(const QColor& light);     // the one to use now in its place
QString html(const QString& text);    // colours written in it, either way
QString plain(const QString& text);   // with the light ones: what is kept in projects and reports

// Graphs dark on the screen too, with the dark theme; exports, layouts and
// reports are always on white.
bool darkGraphs();  // chosen, whatever the theme
void setDarkGraphs(bool on, bool remember = true);

// While one lives graphs and circuits are painted as chosen for the screen;
// everywhere else page() gives its colour back.
class Screen {
public:
    Screen();
    ~Screen();
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;

private:
    bool was_;
};
QColor page(const QColor& c);

// A widget that shows colours chosen by the user, or its own: left as it is.
void keepColours(QObject* w);

class Notifier : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
signals:
    void changed();  // dark() is another
};
Notifier* notifier();

}  // namespace theme
