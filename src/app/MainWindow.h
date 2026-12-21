// Main window: MDI area with worksheets and graphs, project explorer and
// results log; menus for files, sheets, graphs and analyses.
#pragma once

#include <QMainWindow>
#include <QMap>

#include "app/Project.h"

class QMdiArea;
class QMdiSubWindow;
class QTreeWidget;
class QTextBrowser;
class WorksheetWindow;
class GraphWindow;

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
    QMdiSubWindow* addTool(QWidget* w, const QString& title, QSize size = {980, 680});

    // A new graph with the given columns of a sheet (Y columns, X found as in Origin).
    GraphWindow* plotColumns(quint64 sheetId, const QList<int>& cols, SeriesStyle style, GraphWindow* into = nullptr);
    void plotSelection(int style, bool addToActive = false);

    void log(const QString& title, const QString& html);
    void status(const QString& text);
    bool openFile(const QString& path);
    bool importFile(const QString& path);
    QString makeReport();  // Segnala: returns the base path of the files written

protected:
    void closeEvent(QCloseEvent*) override;

private:
    Project* project_;
    QMdiArea* mdi_;
    QTreeWidget* tree_;
    QTextBrowser* log_;
    QMap<quint64, QMdiSubWindow*> windows_;
    quint64 lastSheet_ = 0;

    void buildMenus();
    void buildReportButton();
    void buildSettingsMenu();
    void refreshTree();
    void updateTitle();
    bool maybeSave();
    bool save(bool as);
    void newProject();
    void openProject();
    void importData();
    void treeMenu(const QPoint& pos);
};
