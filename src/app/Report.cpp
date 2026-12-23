#include "app/Report.h"

#include <deque>

#include <QJsonDocument>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMessageBox>
#include <QMutex>
#include <QPainter>
#include <QPixmap>
#include <QStandardPaths>
#include <QStatusBar>
#include <QSysInfo>
#include <QTextBrowser>
#include <QTextStream>

#include "app/EisWindow.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Settings.h"
#include "app/ChromTableWindow.h"
#include "app/ChromWindow.h"
#include "app/PeaksWindow.h"
#include "app/VoltWindow.h"
#include "app/WorksheetWindow.h"

namespace report {
namespace {

struct Entry {
    QDateTime when;
    QString text;
};
std::deque<Entry> boxes, warnings;
QMutex warningsMutex;
QtMessageHandler previousHandler = nullptr;
constexpr size_t kKeep = 30;

void remember(std::deque<Entry>& list, const QString& text) {
    list.push_back({QDateTime::currentDateTime(), text});
    while (list.size() > kKeep) list.pop_front();
}

void messageHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (type != QtDebugMsg && type != QtInfoMsg) {
        QMutexLocker lock(&warningsMutex);
        static const char* names[] = {"debug", "warning", "critical", "fatal", "info"};
        remember(warnings, QString("[%1] %2").arg(names[type], msg));
    }
    if (previousHandler) previousHandler(type, ctx, msg);
}

// Every message box that appears: its title and text.
class BoxWatcher : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() == QEvent::Show)
            if (auto* box = qobject_cast<QMessageBox*>(o)) {
                static const char* icons[] = {"none", "information", "warning", "critical", "question"};
                int ic = static_cast<int>(box->icon());
                remember(boxes, QString("[%1] %2: %3")
                                    .arg(ic >= 0 && ic <= 4 ? icons[ic] : "?", box->windowTitle(),
                                         QString(box->text()).replace('\n', " / ")));
            }
        return QObject::eventFilter(o, e);
    }
};

// Beside the program: in a macOS bundle beside Singularity.app; in an
// AppImage beside the AppImage file.
QString besideProgram() {
    if (const QByteArray image = qgetenv("APPIMAGE"); !image.isEmpty())
        return QFileInfo(QString::fromLocal8Bit(image)).absolutePath();
    QDir dir(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    if (dir.dirName() == "MacOS") {
        dir.cdUp();
        dir.cdUp();
        dir.cdUp();
    }
#endif
    return dir.absolutePath();
}

bool usableFolder(QDir& dir) {
    if (!dir.mkpath("debug") || !dir.cd("debug")) return false;
    QFile probe(dir.filePath(".probe"));
    if (!probe.open(QIODevice::WriteOnly)) return false;
    probe.close();
    probe.remove();
    return true;
}

const char* roleText(sing::ColumnRole r) {
    using R = sing::ColumnRole;
    switch (r) {
    case R::X: return "X";
    case R::Y: return "Y";
    case R::Z: return "Z";
    case R::XErr: return "xErr";
    case R::YErr: return "yErr";
    case R::Label: return "label";
    default: return "none";
    }
}

QString num(double v) { return std::isfinite(v) ? QString::number(v, 'g', 8) : (std::isnan(v) ? "nan" : "inf"); }

void writeSheet(QTextStream& out, const sing::Worksheet& w) {
    out << "sheet \"" << QString::fromStdString(w.name) << "\" id " << w.id << ", " << w.rowCount() << " rows, "
        << w.columns.size() << " columns\n";
    for (const sing::Column& c : w.columns) {
        out << "  " << QString::fromStdString(c.name) << " [" << roleText(c.role)
            << (c.kind == sing::ColumnKind::Text ? std::string(", text")
                                                     : std::string(c.type == sing::NumberType::Integer ? ", int" : ", float") + std::to_string(c.bits)).c_str() << "] \"" << QString::fromStdString(c.longName)
            << "\" unit \"" << QString::fromStdString(c.unit) << "\"" << (c.unitAuto ? "" : " (fixed)");
        if (!c.formula.empty()) out << " = " << QString::fromStdString(c.formula);
        out << ", " << c.size() << " values";
        if (c.kind == sing::ColumnKind::Number && !c.data.empty()) {
            size_t nan = 0;
            for (double v : c.data) nan += std::isnan(v);
            out << " (" << nan << " empty), first " << num(c.data.front()) << ", last " << num(c.data.back());
        }
        out << "\n";
        if (c.reference)
            out << "    REFERENCE: measured vs " << QString::fromStdString(c.reference->measured.name) << " (" << c.reference->measured.e0 << " V), shown vs "
                << QString::fromStdString(c.reference->shown.name) << " (" << c.reference->shown.e0 << " V), pH " << c.reference->pH << ", "
                << c.reference->kelvin << " K\n";
        if (!c.formulaError.empty()) out << "    FORMULA ERROR: " << QString::fromStdString(c.formulaError) << "\n";
        for (const std::string& wn : c.formulaWarnings) out << "    warning: " << QString::fromStdString(wn) << "\n";
    }
}

void writeGraph(QTextStream& out, const Project& p, const GraphSpec& g) {
    out << "graph \"" << g.name << "\" id " << g.id << ", " << g.layers.size() << " layers, size " << static_cast<int>(g.sizeMode) << " " << num(g.size.width() / kMm) << " x " << num(g.size.height() / kMm) << " mm\n";
    for (int li = 0; li < g.layers.size(); ++li) {
        const LayerSpec& L = g.layers[li];
        auto axis = [](const AxisSpec& a) {
            return QString("%1%2%3").arg(a.log ? "log" : "lin", a.reversed ? " reversed" : "",
                                         a.autoRange ? QString(" auto") : QString(" %1..%2").arg(num(a.min), num(a.max)));
        };
        out << "  layer " << li << " \"" << L.title << "\": x " << axis(L.x) << ", y " << axis(L.y) << ", y2 "
            << axis(L.y2) << (L.equalAspect ? ", equal aspect" : "") << "\n";
        auto font = [](const TextStyle& t) {
            return (t.family.isEmpty() ? QString("default") : t.family) + " " + num(t.size) + (t.bold ? " bold" : "") + (t.italic ? " italic" : "");
        };
        if (const SpaceSpec& s = L.space; s.on)
            out << "    in space: view " << num(s.azimuth) << ", " << num(s.elevation) << " zoom " << num(s.zoom) << ", sides " << num(s.depth) << " " << num(s.height) << ", colour " << static_cast<int>(s.colour)
                << ", surface " << static_cast<int>(s.surface) << (s.floorMap ? ", floor map" : "") << (s.perY ? ", a curve each y" : "") << (s.curtain ? ", closed" : "") << "\n";
        for (const AxisSpec* a : {&L.x, &L.y, &L.y2})
            if (a->numbers != TextStyle{} || a->titleStyle != TextStyle{}) out << "    fonts: numbers " << font(a->numbers) << ", title " << font(a->titleStyle) << "\n";
        if (L.legendAt || L.legendStyle != TextStyle{})
            out << "    legend: " << (L.legendAt ? num(L.legendAt->x()) + ", " + num(L.legendAt->y()) : QString("automatic place")) << ", font " << font(L.legendStyle) << "\n";
        for (const CursorSpec& c : L.cursors)
            out << "    cursor " << (c.kind == CursorSpec::Maximum ? "max" : c.kind == CursorSpec::Minimum ? "min" : "free") << " series " << c.series << " at " << num(c.x) << ", " << num(c.y) << "\n";
        for (const SeriesSpec& s : L.series) {
            const sing::Worksheet* w = s.sheet ? p.sheet(s.sheet) : nullptr;
            auto colName = [w](quint64 id) -> QString {
                if (!id) return "row";
                if (w)
                    for (const sing::Column& c : w->columns)
                        if (c.id == id) return QString::fromStdString(c.name);
                return "missing#" + QString::number(id);
            };
            out << "    \"" << s.name << "\" ";
            if (!s.sheet) out << "inline " << s.x.size() << " points";
            else
                out << "sheet " << (w ? "\"" + QString::fromStdString(w->name) + "\"" : QString("(missing)")) << " x "
                    << colName(s.xCol) << " y " << colName(s.yCol) << (s.errCol ? " err " + colName(s.errCol) : QString()) << (s.errXCol ? " errX " + colName(s.errXCol) : QString())
                    << (s.zCol ? " z " + colName(s.zCol) : QString()) << (s.zCols.isEmpty() ? QString() : QString(" z of %1 columns").arg(s.zCols.size()));
            if (s.firstRow || s.lastRow) out << ", rows " << s.firstRow << ".." << s.lastRow;
            out << (s.y2 ? ", right axis" : "") << (s.negateY ? ", -y" : "") << "\n";
        }
    }
}

void drawIcon(QPainter& g) {
    const QColor red(211, 58, 58);
    g.setRenderHint(QPainter::Antialiasing);
    g.setPen(QPen(red, 1.6));
    g.setBrush(Qt::NoBrush);
    g.drawRoundedRect(QRectF(4, 4, 16, 16), 1.5, 1.5);
    g.setPen(QPen(red, 2.4, Qt::SolidLine, Qt::RoundCap));
    g.drawLine(QPointF(12, 7.6), QPointF(12, 13.4));
    g.setPen(Qt::NoPen);
    g.setBrush(red);
    g.drawEllipse(QPointF(12, 16.7), 1.35, 1.35);
}

}  // namespace

void install(QApplication& app) {
    app.installEventFilter(new BoxWatcher(&app));
    previousHandler = qInstallMessageHandler(messageHandler);
}

QIcon icon() {
    QIcon ic;
    for (int scale : {1, 2, 3}) {
        QPixmap pm(24 * scale, 24 * scale);
        pm.fill(Qt::transparent);
        pm.setDevicePixelRatio(scale);
        QPainter g(&pm);
        drawIcon(g);
        g.end();
        ic.addPixmap(pm);
    }
    return ic;
}

QString write(MainWindow& mw, QString* where) {
    QDir dir(besideProgram());
    if (!usableFolder(dir)) {
        // e.g. the program in a folder that cannot be written to
        dir = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Singularity");
        if (!QDir().mkpath(dir.path()) || !usableFolder(dir)) {
            if (where) *where = dir.path();
            return {};
        }
    }
    if (where) *where = QDir::toNativeSeparators(dir.path());
    QString stamp = "debug" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    for (int n = 2; QFileInfo::exists(dir.filePath(stamp + ".dmp")); ++n)
        stamp = stamp.section('_', 0, 0) + "_" + QString::number(n);

    // the window first, as it is
    const bool shot = mw.grab().save(dir.filePath(stamp + ".png"));
    QString projectErr;
    const bool saved = mw.project()->writeTo(dir.filePath(stamp + ".sgp"), &projectErr);

    QFile file(dir.filePath(stamp + ".dmp"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return {};
    QTextStream out(&file);
    const Project& p = *mw.project();
    out << "# Singularity debug report\n"
        << "# Plain text for whoever works on the code: the state of the program when Segnala was pressed.\n"
        << "# The project is in " << stamp << ".sgp beside this file, the window as it looked in " << stamp
        << ".png.\n\n";
    out << "reported: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n"
        << "build: version " << SINGULARITY_VERSION << ", compiled " << __DATE__ << " " << __TIME__ << ", Qt "
        << qVersion() << "\n"
        << "system: " << QSysInfo::prettyProductName() << " " << QSysInfo::currentCpuArchitecture() << "\n"
        << "language: " << lang::current() << ", decimal separator sheets '" << prefs::sheetDecimal() << "' graphs '"
        << prefs::graphDecimal() << "'\n"
        << "project: " << (p.filePath.isEmpty() ? QString("(not saved)") : p.filePath)
        << (p.isModified() ? " (modified)" : "") << "\n"
        << "files: " << stamp << ".sgp " << (saved ? "saved" : "NOT saved: " + projectErr) << ", " << stamp << ".png "
        << (shot ? "saved" : "NOT saved") << "\n\n";

    out << "== Windows (front last) ==\n";
    QMdiArea* mdi = mw.findChild<QMdiArea*>();
    if (mdi)
        for (QMdiSubWindow* sw : mdi->subWindowList(QMdiArea::StackingOrder)) {
            QWidget* w = sw->widget();
            QString kind = qobject_cast<WorksheetWindow*>(w) ? "sheet"
                           : qobject_cast<GraphWindow*>(w)   ? "graph"
                           : qobject_cast<EisWindow*>(w)     ? "impedance"
                           : qobject_cast<VoltWindow*>(w)    ? "voltammetry"
                           : qobject_cast<ChromWindow*>(w)   ? "chromatography"
                           : qobject_cast<PeaksWindow*>(w)   ? "peaks"
                                                             : (w ? w->metaObject()->className() : "?");
            out << "  " << kind << " \"" << sw->windowTitle() << "\" " << sw->geometry().width() << "x"
                << sw->geometry().height() << (sw->isMinimized() ? " minimized" : "")
                << (sw == mdi->activeSubWindow() ? " ACTIVE" : "") << "\n";
            if (auto* e = qobject_cast<EisWindow*>(w))
                for (const QString& l : e->debugState().split('\n')) out << "      " << l << "\n";
            if (auto* v = qobject_cast<VoltWindow*>(w))
                for (const QString& l : v->debugState().split('\n')) out << "      " << l << "\n";
            if (auto* c = qobject_cast<ChromWindow*>(w))
                for (const QString& l : c->debugState().split('\n')) out << "      " << l << "\n";
            if (auto* c = qobject_cast<PeaksWindow*>(w))
                for (const QString& l : c->debugState().split('\n')) out << "      " << l << "\n";
            if (auto* c = qobject_cast<ChromTableWindow*>(w))
                for (const QString& l : c->debugState().split('\n')) out << "      " << l << "\n";
        }
    out << "status bar: " << mw.statusBar()->currentMessage() << "\n\n";

    out << "== Sheets ==\n";
    for (const auto& w : p.sheets) writeSheet(out, *w);
    out << "\n== Constants ==\n";
    for (const auto& k : p.constants())
        out << "  $" << QString::fromStdString(k.name) << " = " << num(k.value) << " " << QString::fromStdString(k.unit)
            << (k.formula.empty() ? "" : "  <- ") << QString::fromStdString(k.formula) << (k.error.empty() ? "" : "  ERROR: ") << QString::fromStdString(k.error) << "\n";
    out << "\n== Graphs ==\n";
    for (const auto& g : p.graphs) writeGraph(out, p, *g);
    for (const auto& l : p.layouts) {
        out << "layout \"" << l->name << "\" id " << l->id << ", arrangement " << static_cast<int>(l->arrangement) << ", index " << l->index << "\n";
        const auto r = p.layoutPlaces(*l);
        for (int k = 0; k < r.size(); ++k)
            out << "    graph " << l->items[k].graph << " span " << l->items[k].span << " at " << num(r[k].x() / kMm) << ", " << num(r[k].y() / kMm) << " mm, " << num(r[k].width() / kMm) << " x " << num(r[k].height() / kMm) << "\n";
    }
    for (const auto& s : p.presets) out << "preset " << s->kind << " \"" << s->name << "\" id " << s->id << "\n";
    for (const auto& n : p.notes) out << "note \"" << n->name << "\" id " << n->id << ", " << n->text.size() << " characters\n";
    for (const auto& s : p.scripts) out << "script \"" << s->name << "\" id " << s->id << ", " << s->text.size() << " characters\n";

    out << "\n== Analyses ==\n";
    for (const auto& a : p.analyses)
        out << a->kind << " \"" << a->name << "\" id " << a->id << "\n  "
            << QJsonDocument(a->state).toJson(QJsonDocument::Compact) << "\n";

    out << "\n== Calibrations ==\n";
    for (const auto& c : p.calibrations) out << QJsonDocument(toJson(c)).toJson(QJsonDocument::Compact) << "\n";

    out << "\n== Last message boxes (newest last) ==\n";
    if (boxes.empty()) out << "  (none)\n";
    for (const Entry& e : boxes) out << "  " << e.when.toString("HH:mm:ss") << " " << e.text << "\n";
    out << "\n== Last Qt warnings (newest last) ==\n";
    {
        QMutexLocker lock(&warningsMutex);
        if (warnings.empty()) out << "  (none)\n";
        for (const Entry& e : warnings) out << "  " << e.when.toString("HH:mm:ss") << " " << e.text << "\n";
    }
    out << "\n== Results panel (last 80 lines) ==\n";
    if (auto* log = mw.findChild<QTextBrowser*>("resultsLog")) {
        QStringList lines = log->toPlainText().split('\n');
        for (qsizetype k = std::max<qsizetype>(0, lines.size() - 80); k < lines.size(); ++k) out << "  " << lines[k] << "\n";
    }
    out.flush();
    const bool ok = file.error() == QFileDevice::NoError;
    file.close();
    return ok ? dir.filePath(stamp) : QString();
}

}  // namespace report
