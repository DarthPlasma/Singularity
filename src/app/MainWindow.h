// Main window: MDI area with worksheets and graphs, project explorer and
// results log; menus for files, sheets, graphs and analyses.
#pragma once

#include <QMainWindow>
#include <QMap>

#include "app/Project.h"
#include "app/Recovery.h"

class QMdiArea;
class QMdiSubWindow;
class QTreeWidget;
class QMenu;
class QTimer;
class QTextBrowser;
class WorksheetWindow;
class GraphWindow;
class LayoutWindow;
class NoteWindow;
class ScriptWindow;
class Calculator;
class PeriodicTable;

namespace sing {
class Worksheet;
}
struct ImportedFile;
class Updates;
namespace mcp {
class Server;
}

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;
    Project* project() const { return project_; }

    WorksheetWindow* activeSheetWindow() const;
    WorksheetWindow* lastSheetWindow() const;  // active or last used
    GraphWindow* activeGraphWindow() const;
    WorksheetWindow* openSheet(quint64 id);
    GraphWindow* openGraph(quint64 id);
    LayoutWindow* openLayout(quint64 id);
    NoteWindow* openNote(quint64 id);
    ScriptWindow* openScript(quint64 id);
    ScriptWindow* activeScriptWindow() const;
    // A new layout, with a graph if one is given, and its dialog.
    void newLayout(quint64 graph = 0, bool ask = true);
    void newNote();
    Calculator* openCalculator();
    PeriodicTable* openPeriodicTable();
    // An analysis of the project ("eis", "volt"): new on a sheet, or opened again.
    QWidget* newAnalysis(const QString& kind, quint64 sheetId);
    QWidget* openAnalysis(quint64 id);
    QWidget* makeView(const QString& kind, quint64 sheetId);  // the widget of an analysis, not shown; nullptr: unknown kind
    void analysisTouched(QWidget* w);  // its window changed: into the project

    // A new graph with the given columns of a sheet (Y columns, X found as in Origin).
    GraphWindow* plotColumns(quint64 sheetId, const QList<int>& cols, SeriesStyle style, GraphWindow* into = nullptr);
    void plotSelection(int style, bool addToActive = false);
    void plotMap(bool space = false);

    // In Risultati; record: also among the results that a report can take.
    void log(const QString& title, const QString& html, bool record = true);
    struct Record {
        QString title, time, html;
    };
    const QVector<Record>& records() const { return records_; }
    void makePdfReport();
    void status(const QString& text);
    bool openFile(const QString& path);
    int importFiles(const QStringList& paths);  // asks, for all of them at once if wanted; how many sheets
    // From the recent projects, dropped files and the system: asks to save first.
    bool openAsking(const QString& path);
    void openDropped(const QStringList& paths);
    // What a real session has and the scripted ones do not: the copy kept while
    // working, in this folder, and the recent projects, under this settings key.
    void startSession(const QString& recoveryFolder, const QString& recentKey);
    void autosave();       // the copy, if something changed since the last one
    void offerRecovery();  // the project left by a crash, if any
    QStringList recentProjects() const;
    sing::Worksheet* addImported(const QString& path, const ImportedFile& f);
    void remove(int kind, quint64 id);  // anything of the tree, with its window
    bool saveTo(const QString& path, QString* err);
    void setNote(quint64 id, const QString& text);
    // While the list lives, refused names go there and not in a box.
    std::shared_ptr<QStringList> quietly();
    mcp::Server* mcp() const { return mcp_; }
    Updates* updates() const { return updates_; }
    QString makeReport();  // Segnala: returns the base path of the files written

protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    Project* project_;
    QMdiArea* mdi_;
    QTreeWidget* tree_;
    QTextBrowser* log_;
    QVector<Record> records_;  // of this project, since it was opened
    Calculator* calculator_ = nullptr;
    PeriodicTable* elements_ = nullptr;
    QMap<quint64, QMdiSubWindow*> windows_;
    quint64 lastSheet_ = 0;
    std::unique_ptr<Recovery> recovery_;
    QTimer* autosaveTimer_ = nullptr;
    quint64 copiedRevision_ = 0;
    bool copyFailed_ = false;  // said once
    QString recentKey_;
    QMenu* recent_ = nullptr;
    void addRecent(const QString& path);
    void setRecent(const QStringList& paths);
    void fillRecent();
    void openWindows();  // of everything in the project

    void buildMenus();
    void buildReportButton();
    void buildSettingsMenu();
    void refreshTree();
    LayoutWindow* activeLayoutWindow() const;
    NoteWindow* activeNoteWindow() const;
    void addWindow(quint64 id, QWidget* w, const QString& title, int icon, QSize size);
    void syncAnalysis(quint64 id);
    void syncAnalyses();
    void updateTitle();
    bool maybeSave();
    bool save(bool as);
    void newProject();
    void openProject();
    void importData();
    mcp::Server* mcp_ = nullptr;
    Updates* updates_ = nullptr;
    std::weak_ptr<QStringList> quiet_;
    void treeMenu(const QPoint& pos);
};
