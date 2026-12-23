#include <QApplication>
#include <algorithm>
#include <clocale>
#include <cstring>
#include <QFileOpenEvent>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QTimer>

#include "app/Demo.h"
#include "app/Lang.h"
#include "app/Report.h"
#include "app/Theme.h"
#include "app/MainWindow.h"
#include "app/Mcp.h"
#include "app/Script.h"
#include "app/Updates.h"

namespace {
class App : public QApplication {
public:
    using QApplication::QApplication;
    MainWindow* main = nullptr;

protected:
    bool event(QEvent* e) override {
        if (e->type() == QEvent::FileOpen && main) {
            main->openAsking(static_cast<QFileOpenEvent*>(e)->file());
            return true;
        }
        return QApplication::event(e);
    }
};
}  // namespace

int main(int argc, char** argv) {
    // started by Claude: passes its requests to the window that is open, no window here
    if (argc > 1 && std::strcmp(argv[1], "--mcp") == 0) return mcp::bridge(argc, argv);
    App app(argc, argv);
    // numbers in files and formulas always use the decimal point
    std::setlocale(LC_NUMERIC, "C");
    QApplication::setOrganizationName("Singularity");
    QApplication::setApplicationName("Singularity");
    QApplication::setApplicationVersion(SINGULARITY_VERSION);
    lang::install(app);  // Impostazioni › Lingua
    // the pictures of the manual and the checks are always light, unless told
    const auto given = app.arguments();
    const bool made = std::any_of(given.begin(), given.end(), [](const QString& a) { return a.startsWith("--demo-") || a == "--make-examples"; });
    theme::install(app, made);
    if (made && given.contains("--dark")) theme::setMode(theme::Mode::Dark, false);
    if (made && given.contains("--dark-graphs")) theme::setDarkGraphs(true, false);
    report::install(app);  // message boxes and warnings remembered for Segnala
    QApplication::setWindowIcon(QIcon(":/icon/singularity.png"));

    // scripts/make-icons.sh: --render-svg in.svg out.png size (no window)
    if (int at = app.arguments().indexOf("--render-svg"); at > 0 && at + 3 < app.arguments().size()) {
        const QStringList a = app.arguments();
        QSvgRenderer svg(a[at + 1]);
        const int size = a[at + 3].toInt();
        QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        svg.render(&p, QRectF(0, 0, size, size));
        p.end();
        return svg.isValid() && img.save(a[at + 2]) ? 0 : 1;
    }
    MainWindow w;
    app.main = &w;
    w.show();
    QStringList args = app.arguments();
    if (int at = args.indexOf("--demo-figures"); at > 0 && at + 1 < args.size()) {
        demo::figures(w, args[at + 1]);
        return 0;
    }
    if (int at = args.indexOf("--make-examples"); at > 0 && at + 1 < args.size()) return demo::examples(w, args[at + 1]) ? 0 : 1;
    if (int at = args.indexOf("--demo-mcp"); at > 0 && at + 1 < args.size()) return demo::mcp(w, args[at + 1]) ? 0 : 1;
    if (int at = args.indexOf("--demo-methods"); at > 0 && at + 1 < args.size()) return demo::methods(w, args[at + 1]) ? 0 : 1;
    if (int at = args.indexOf("--demo-graphs"); at > 0 && at + 1 < args.size()) return demo::graphs(w, args[at + 1]) ? 0 : 1;
    if (int at = args.indexOf("--demo-sheets"); at > 0 && at + 1 < args.size()) return demo::sheets(w, args[at + 1]) ? 0 : 1;
    if (int at = args.indexOf("--demo-peaks"); at > 0 && at + 1 < args.size()) return demo::peaks(w, args[at + 1]) ? 0 : 1;
    if (int at = args.indexOf("--demo-report"); at > 0 && at + 2 < args.size()) return demo::pdfReport(w, args[at + 1], args[at + 2]) ? 0 : 1;
    if (int at = args.indexOf("--demo-scripts"); at > 0 && at + 1 < args.size()) return demo::scripts(w, args[at + 1]) ? 0 : 1;
    int demoAt = args.indexOf("--demo-shots");
    if (demoAt > 0 && demoAt + 1 < args.size()) {
        demo::run(w, args[demoAt + 1], demoAt + 2 < args.size() ? args[demoAt + 2] : QString());
        return 0;
    }
    // a program that dies without saving, for the check of the recovery
    if (int at = args.indexOf("--demo-crash"); at > 0 && at + 1 < args.size()) demo::crash(w, args[at + 1]);
    if (args.contains("--check-updates")) return w.updates()->probe();
    w.startSession(Recovery::defaultFolder(), "recentProjects");
    w.mcp()->restore();
    script::setRemember(true);
    for (int i = 1; i < args.size(); ++i) w.openFile(args[i]);
    QTimer::singleShot(0, &w, &MainWindow::offerRecovery);
    QTimer::singleShot(3000, w.updates(), &Updates::atStart);
    return app.exec();
}
