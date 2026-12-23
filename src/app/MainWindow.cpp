#include "app/MainWindow.h"
#include "app/Theme.h"
#include "app/AnalysisView.h"
#include "app/EisWindow.h"
#include "app/ChromTableWindow.h"
#include "app/ChromWindow.h"
#include "app/PeaksWindow.h"
#include "app/VoltWindow.h"

#include <cmath>

#include <QAction>
#include <QActionGroup>
#include <QDesktopServices>
#include <QProcess>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDockWidget>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTreeWidget>
#include <algorithm>
#include <optional>
#include <utility>

#include "app/Analysis.h"
#include "app/Lang.h"
#include "app/Report.h"
#include "app/Settings.h"
#include "app/Workbook.h"
#include "app/Dialogs.h"
#include "app/Mcp.h"
#include "app/Calculator.h"
#include "app/Batch.h"
#include "app/GraphWindow.h"
#include "app/ImpedanceGraph.h"
#include "app/LayoutWindow.h"
#include "app/MapDialog.h"
#include "app/NoteWindow.h"
#include "app/Script.h"
#include "app/PdfReportDialog.h"
#include "app/PeriodicTable.h"
#include "app/Presets.h"
#include "app/PlotDialogs.h"
#include "app/TableDialogs.h"
#include "app/Updates.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnRole;
using sing::Worksheet;

namespace {
constexpr int kIdRole = Qt::UserRole + 1;
constexpr int kKindRole = Qt::UserRole + 2;  // 1 sheet, 2 graph, 3 analysis, 4 layout, 5 note, 6 preset; negative: their group
}

MainWindow::MainWindow() {
    project_ = new Project(this);
    mdi_ = new QMdiArea;
    mdi_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    mdi_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    mdi_->setBackground(theme::tint(QColor(214, 219, 226)));
    setCentralWidget(mdi_);

    tree_ = new QTreeWidget;
    tree_->setHeaderHidden(true);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    auto* dockP = new QDockWidget(tx("Progetto"), this);
    dockP->setObjectName("dockProject");
    dockP->setWidget(tree_);
    addDockWidget(Qt::LeftDockWidgetArea, dockP);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) {
        quint64 id = it->data(0, kIdRole).toULongLong();
        int kind = it->data(0, kKindRole).toInt();
        if (kind == 1) openSheet(id);
        else if (kind == 2) openGraph(id);
        else if (kind == 3) openAnalysis(id);
        else if (kind == 4) openLayout(id);
        else if (kind == 5) openNote(id);
        else if (kind == 7) openScript(id);
        else if (kind == 6) status(tx("Un preset si applica con il tasto destro su un grafico o su un layout › Applica preset."));
    });
    connect(tree_, &QWidget::customContextMenuRequested, this, &MainWindow::treeMenu);

    log_ = new QTextBrowser;
    log_->setObjectName("resultsLog");
    log_->setOpenLinks(false);
    connect(log_, &QTextBrowser::anchorClicked, this, [](const QUrl& u) { QDesktopServices::openUrl(u); });
    auto* dockL = new QDockWidget(tx("Risultati"), this);
    dockL->setObjectName("dockLog");
    dockL->setWidget(log_);
    addDockWidget(Qt::BottomDockWidgetArea, dockL);
    resizeDocks({dockP}, {210}, Qt::Horizontal);
    resizeDocks({dockL}, {170}, Qt::Vertical);

    connect(theme::notifier(), &theme::Notifier::changed, this, [this] {
        mdi_->setBackground(theme::tint(QColor(214, 219, 226)));
        QScrollBar* bar = log_->verticalScrollBar();
        const int at = bar->value();
        log_->setHtml(theme::html(log_->toHtml()));
        bar->setValue(at);
    });
    connect(project_, &Project::structureChanged, this, &MainWindow::refreshTree);
    connect(project_, &Project::notice, this, &MainWindow::status);
    connect(project_, &Project::conflict, this, [this](const QString& t) {
        if (auto list = quiet_.lock()) return void(list->append(t));
        auto* box = new QMessageBox(QMessageBox::Warning, tx("Nome rifiutato"), t, QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();  // the cell editor is still closing
    });
    connect(project_, &Project::aboutToWrite, this, &MainWindow::syncAnalyses);
    connect(project_, &Project::modifiedChanged, this, &MainWindow::updateTitle);
    connect(project_, &Project::modifiedChanged, this, [this](bool m) {
        if (!m && recovery_) recovery_->clear();  // saved, or another project
    });
    setAcceptDrops(true);
    connect(mdi_, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow* w) {
        if (w)
            if (auto* sw = qobject_cast<WorksheetWindow*>(w->widget())) lastSheet_ = sw->sheetId();
    });

    buildMenus();
    buildReportButton();
    // a separator changed in Impostazioni: sheets and graphs drawn again
    connect(prefs::notifier(), &prefs::Notifier::changed, this, [this] {
        for (QWidget* w : mdi_->findChildren<QWidget*>()) w->update();
    });
    statusBar()->showMessage(tx("Pronto"));
    resize(1440, 900);

    // start with an empty sheet, like Origin
    Worksheet* w = project_->addSheet();
    w->addColumn(ColumnRole::X);
    w->addColumn(ColumnRole::Y);
    project_->setModified(false);
    openSheet(w->id);
    updateTitle();
}

MainWindow::~MainWindow() {
    for (QMdiSubWindow* w : windows_) w->disconnect(this);
    windows_.clear();
}

// ------------------------------------------------------------- Segnala

void MainWindow::buildReportButton() {
    auto* button = new QToolButton;
    button->setIcon(report::icon());
    button->setIconSize({22, 22});
    button->setAutoRaise(true);
    button->setText(tx("Segnala"));
    button->setToolTip(tx("<b>Segnala</b><br>Salva nella cartella «debug», accanto al programma, quello che serve a chi "
                       "lo sviluppa per capire un problema: una descrizione dello stato del programma (.dmp), il "
                       "progetto com'è (.sgp) e un'immagine della finestra (.png)."));
    connect(button, &QToolButton::clicked, this, &MainWindow::makeReport);
#ifdef Q_OS_MACOS
    // the menu bar is the system's: the button goes in the window's top bar, on the right
    auto* bar = addToolBar(tx("Segnala"));
    bar->setObjectName("reportBar");
    bar->setMovable(false);
    bar->setFloatable(false);
    bar->toggleViewAction()->setVisible(false);
    auto* spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    bar->addWidget(button);
    setUnifiedTitleAndToolBarOnMac(true);
#else
    menuBar()->setCornerWidget(button, Qt::TopRightCorner);
#endif
}

QString MainWindow::makeReport() {
    QString folder;
    const QString base = report::write(*this, &folder);
    if (base.isEmpty()) {
        status(QString(tx("Impossibile scrivere la segnalazione in %1")).arg(folder));
        return {};
    }
    const QString name = QFileInfo(base).fileName();
    status(QString(tx("Segnalato: %1.dmp, .sgp e .png in %2")).arg(name, folder));
    log(tx("Segnalazione"), QString(tx("Salvati <b>%1</b>.dmp, .sgp e .png nella cartella <a href=\"%2\">%3</a>."))
                            .arg(name, QUrl::fromLocalFile(QFileInfo(base).absolutePath()).toString(),
                                 folder.toHtmlEscaped()), false);
    return base;
}

// ------------------------------------------------------------ Impostazioni

void MainWindow::buildSettingsMenu() {
    QMenu* menu = menuBar()->addMenu(tx("I&mpostazioni"));
    auto decimalMenu = [menu](const QString& title, QChar now, void (*set)(QChar)) {
        QMenu* sub = menu->addMenu(title);
        auto* group = new QActionGroup(sub);
        const std::pair<QChar, QString> choices[] = {{'.', tx("Punto ( 1.5 )")}, {',', tx("Virgola ( 1,5 )")}};
        for (const auto& choice : choices) {
            const QChar c = choice.first;
            QAction* a = sub->addAction(choice.second);
            a->setCheckable(true);
            a->setChecked(now == c);
            a->setMenuRole(QAction::NoRole);
            group->addAction(a);
            QObject::connect(a, &QAction::triggered, sub, [set, c] { set(c); });
        }
    };
    decimalMenu(tx("Separatore decimale nei fogli"), prefs::sheetDecimal(), prefs::setSheetDecimal);
    decimalMenu(tx("Separatore decimale nei grafici"), prefs::graphDecimal(), prefs::setGraphDecimal);
    QAction* note = menu->addAction(tx("Formule e file di testo usano sempre il punto"));
    note->setEnabled(false);
    menu->addSeparator();
    QMenu* themes = menu->addMenu(tx("Tema"));
    auto* one = new QActionGroup(themes);
    const std::pair<theme::Mode, QString> themeChoices[] = {{theme::Mode::System, tx("Come il sistema")}, {theme::Mode::Light, tx("Chiaro")}, {theme::Mode::Dark, tx("Scuro")}};
    for (const auto& choice : themeChoices) {
        const theme::Mode m = choice.first;
        QAction* a = themes->addAction(choice.second);
        a->setCheckable(true);
        a->setChecked(theme::mode() == m);
        a->setMenuRole(QAction::NoRole);
        one->addAction(a);
        connect(a, &QAction::triggered, this, [m] { theme::setMode(m); });
    }
    themes->addSeparator();
    QAction* graphs = themes->addAction(tx("Grafici scuri sullo schermo"));
    graphs->setCheckable(true);
    graphs->setChecked(theme::darkGraphs());
    graphs->setEnabled(theme::dark());
    graphs->setMenuRole(QAction::NoRole);
    connect(graphs, &QAction::toggled, this, [](bool on) { theme::setDarkGraphs(on); });
    connect(theme::notifier(), &theme::Notifier::changed, graphs, [graphs] { graphs->setEnabled(theme::dark()); });
    QMenu* languages = menu->addMenu(tx("Lingua"));
    auto* group = new QActionGroup(languages);
    for (const lang::Language& l : lang::all()) {
        const QString code = l.code;
        QAction* a = languages->addAction(l.name);
        a->setCheckable(true);
        a->setChecked(lang::current() == code);
        a->setMenuRole(QAction::NoRole);
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, code] {
            if (lang::current() == code) return;
            lang::setChosen(code);
            auto answer = QMessageBox::question(this, tx("Lingua"),
                                                tx("La lingua cambia riavviando Singularity. Riavviarlo adesso?"),
                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (answer == QMessageBox::Yes && close())
                QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
        });
    }
    menu->addSeparator();
    QAction* news = menu->addAction(tx("Avvisa se c'è una versione nuova"));
    news->setCheckable(true);
    news->setChecked(Updates::enabled());
    connect(news, &QAction::toggled, this, [](bool on) { Updates::setEnabled(on); });
}

// ------------------------------------------------------------------ menus

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(tx("&File"));
    file->addAction(tx("Nuovo progetto"), QKeySequence::New, this, &MainWindow::newProject);
    file->addAction(tx("Apri progetto…"), QKeySequence::Open, this, &MainWindow::openProject);
    recent_ = file->addMenu(tx("Progetti recenti"));
    fillRecent();
    file->addAction(tx("Salva"), QKeySequence::Save, this, [this] { save(false); });
    file->addAction(tx("Salva con nome…"), QKeySequence::SaveAs, this, [this] { save(true); });
    file->addSeparator();
    file->addAction(tx("Importa dati…"), QKeySequence(Qt::CTRL | Qt::Key_I), this, &MainWindow::importData);
    file->addAction(tx("Esporta foglio…"), this, [this] {
        if (auto* s = activeSheetWindow()) s->exportText();
    });
    file->addAction(tx("Esporta grafico…"), QKeySequence(Qt::CTRL | Qt::Key_E), this, [this] {
        if (auto* g = activeGraphWindow()) g->exportImage();
        else if (auto* l = activeLayoutWindow()) l->exportImage();
    });
    file->addAction(tx("Report in PDF…"), this, &MainWindow::makePdfReport);
    file->addAction(tx("Importa preset (.gsd)…"), this, [this] { presets::importFiles(project_, this); });
    file->addSeparator();
    file->addAction(tx("Esci"), QKeySequence::Quit, this, &QWidget::close);

    QMenu* ed = menuBar()->addMenu(tx("&Modifica"));
    ed->addAction(tx("Annulla"), QKeySequence::Undo, this, [this] {
        if (auto* s = activeSheetWindow()) project_->undo(s->sheetId());
        else if (auto* g = activeGraphWindow()) {
            if (!project_->undoGraph(g->graphId())) status(tx("Niente da annullare in questo grafico."));
        }
        else if (auto* l = activeLayoutWindow()) {  // the graph changed from there
            if (!l->step(true)) status(tx("Niente da annullare nei grafici di questo layout."));
        }
        else if (auto* n = activeNoteWindow()) n->undo();
        else if (auto* c = activeScriptWindow()) c->editor()->undo();
    });
    ed->addAction(tx("Ripeti"), QKeySequence::Redo, this, [this] {
        if (auto* s = activeSheetWindow()) project_->redo(s->sheetId());
        else if (auto* g = activeGraphWindow()) {
            if (!project_->redoGraph(g->graphId())) status(tx("Niente da ripetere in questo grafico."));
        }
        else if (auto* l = activeLayoutWindow()) {
            if (!l->step(false)) status(tx("Niente da ripetere nei grafici di questo layout."));
        }
        else if (auto* n = activeNoteWindow()) n->redo();
        else if (auto* c = activeScriptWindow()) c->editor()->redo();
    });
    ed->addSeparator();
    ed->addAction(tx("Copia"), this, [this] {
        if (auto* s = activeSheetWindow()) s->copy();
        else if (auto* n = activeNoteWindow()) n->copy();
        else if (auto* c = activeScriptWindow()) (c->output()->hasFocus() ? c->output() : c->editor())->copy();
    });
    ed->addAction(tx("Incolla"), this, [this] {
        if (auto* s = activeSheetWindow()) s->paste();
        else if (auto* n = activeNoteWindow()) n->paste();
        else if (auto* c = activeScriptWindow()) c->editor()->paste();
    });
    ed->addAction(tx("Cancella"), this, [this] {
        if (auto* s = activeSheetWindow()) s->clearSelection();
        else if (auto* n = activeNoteWindow()) n->textCursor().removeSelectedText();
        else if (auto* c = activeScriptWindow()) c->editor()->textCursor().removeSelectedText();
        else if (auto* g = activeGraphWindow()) g->plot()->removeSelectedCursor();
    });

    ed->addSeparator();
    ed->addAction(tx("Trova e sostituisci…"), QKeySequence::Find, this, [this] {
        if (auto* s = activeSheetWindow()) s->find();
        else status(tx("Apri prima un foglio."));
    });

    QMenu* sh = menuBar()->addMenu(tx("&Foglio"));
    sh->addAction(tx("Nuovo foglio"), QKeySequence(Qt::CTRL | Qt::Key_T), this, [this] {
        Worksheet* w = project_->addSheet();
        w->addColumn(ColumnRole::X);
        w->addColumn(ColumnRole::Y);
        openSheet(w->id);
    });
    sh->addAction(tx("Nuova nota di testo"), this, &MainWindow::newNote);
    sh->addSeparator();
    auto onSheet = [this](auto fn) {
        return [this, fn] {
            if (auto* s = activeSheetWindow()) fn(s);
        };
    };
    sh->addAction(tx("Aggiungi colonna"), QKeySequence(Qt::CTRL | Qt::Key_D), this, onSheet([](WorksheetWindow* s) { s->addColumn(); }));
    sh->addAction(tx("Inserisci colonna"), this, onSheet([](WorksheetWindow* s) { s->insertColumn(); }));
    sh->addAction(tx("Elimina colonne"), this, onSheet([](WorksheetWindow* s) { s->deleteColumns(); }));
    sh->addSeparator();
    QMenu* roles = sh->addMenu(tx("Imposta come"));
    for (ColumnRole r : {ColumnRole::X, ColumnRole::Y, ColumnRole::Z, ColumnRole::YErr, ColumnRole::XErr, ColumnRole::Label,
                         ColumnRole::None})
        roles->addAction(tx(sing::roleName(r)), this, onSheet([r](WorksheetWindow* s) { s->setRole(r); }));
    sh->addAction(tx("Imposta valori (formula)…"), QKeySequence(Qt::CTRL | Qt::Key_Q), this,
                  onSheet([](WorksheetWindow* s) { s->setColumnFormula(); }));
    sh->addAction(tx("Converti unità…"), this, onSheet([](WorksheetWindow* s) { s->convertUnits(); }));
    sh->addAction(tx("Proprietà colonna…"), this, onSheet([](WorksheetWindow* s) { s->columnProperties(); }));
    sh->addAction(tx("Riempi con numeri di riga"), this, onSheet([](WorksheetWindow* s) { s->fillRowNumbers(); }));
    sh->addSeparator();
    sh->addAction(tx("Ordina (crescente)"), this, onSheet([](WorksheetWindow* s) { s->sortBy(true); }));
    sh->addAction(tx("Ordina (decrescente)"), this, onSheet([](WorksheetWindow* s) { s->sortBy(false); }));
    sh->addSeparator();
    sh->addAction(tx("Filtra…"), this, onSheet([](WorksheetWindow* s) { s->filterColumn(); }));
    sh->addAction(tx("Togli i filtri"), this, onSheet([](WorksheetWindow* s) { s->clearFilters(); }));
    sh->addAction(tx("Copia le righe filtrate in un foglio nuovo"), this, onSheet([](WorksheetWindow* s) { s->copyFiltered(); }));
    sh->addAction(tx("Unisci due fogli…"), this, [this] { tables::joinAsking(*this); });
    sh->addAction(tx("Tabella pivot…"), this, [this] { tables::pivotAsking(*this); });

    QMenu* gr = menuBar()->addMenu(tx("&Grafico"));
    gr->addAction(tx("Linea"), this, [this] { plotSelection(static_cast<int>(SeriesStyle::Line)); });
    gr->addAction(tx("Dispersione"), this, [this] { plotSelection(static_cast<int>(SeriesStyle::Scatter)); });
    gr->addAction(tx("Linea + simboli"), this, [this] { plotSelection(static_cast<int>(SeriesStyle::LineSymbol)); });
    gr->addAction(tx("Colonne"), this, [this] { plotSelection(static_cast<int>(SeriesStyle::Columns)); });
    gr->addAction(tx("Mappa di colore…"), this, [this] { plotMap(); });
    gr->addAction(tx("Grafico 3D…"), this, [this] { plotMap(true); });
    gr->addAction(tx("Impedenza…"), this, [this] {
        impedance::SpectraDialog dlg(*project_, this);
        if (dlg.exec() == QDialog::Accepted) impedance::draw(*this, dlg.chosen(), dlg.kind(), dlg.fits(), dlg.circuit());
    });
    gr->addSeparator();
    gr->addAction(tx("Aggiungi le colonne selezionate all'ultimo grafico"), this,
                  [this] { plotSelection(static_cast<int>(SeriesStyle::Line), true); });
    gr->addSeparator();
    gr->addAction(tx("Nuovo layout…"), this, [this] {
        auto* g = activeGraphWindow();
        newLayout(g ? g->graphId() : 0);
    });
    gr->addSeparator();
    gr->addAction(tx("Aggiungi serie…"), this, [this] {
        if (auto* g = activeGraphWindow()) g->properties(0, true);
    });
    gr->addAction(tx("Escludi punti con il mouse"), this, [this] {
        if (auto* g = activeGraphWindow()) g->plot()->setMaskMode(!g->plot()->maskMode());
        else status(tx("Porta in primo piano il grafico di cui escludere i punti."));
    });
    gr->addAction(tx("Riquadro ingrandito"), this, [this] {
        if (auto* g = activeGraphWindow()) g->plot()->setInsetMode(!g->plot()->insetMode());
        else status(tx("Porta in primo piano il grafico di cui ingrandire una zona."));
    });
    gr->addAction(tx("Intervallo degli assi…"), this, [this] {
        if (auto* g = activeGraphWindow()) AxisRangeDialog(g->plot(), 0, this).exec();
    });
    gr->addAction(tx("Proprietà del grafico…"), this, [this] {
        if (auto* g = activeGraphWindow()) g->properties(0);
    });
    gr->addAction(tx("Scala automatica"), this, [this] {
        if (auto* g = activeGraphWindow()) g->plot()->autoscale(-1);
    });
    gr->addAction(tx("Esporta immagine…"), this, [this] {
        if (auto* g = activeGraphWindow()) g->exportImage();
        else if (auto* l = activeLayoutWindow()) l->exportImage();
    });

    analysis::buildMenus(*this, menuBar());
    script::buildMenu(*this, menuBar()->addMenu(tx("Script")));

    updates_ = new Updates(this);
    buildSettingsMenu();
    mcp_ = new mcp::Server(this);
    mcp_->buildMenu(menuBar()->addMenu("MCP"));

    QMenu* win = menuBar()->addMenu(tx("Fi&nestra"));
    win->addAction(tx("Affianca"), mdi_, &QMdiArea::tileSubWindows);
    win->addAction(tx("A cascata"), mdi_, &QMdiArea::cascadeSubWindows);
    win->addAction(tx("Schede"), this, [this] {
        mdi_->setViewMode(mdi_->viewMode() == QMdiArea::TabbedView ? QMdiArea::SubWindowView : QMdiArea::TabbedView);
        mdi_->setTabsClosable(true);
        mdi_->setTabsMovable(true);
    });
    win->addAction(tx("Chiudi tutte"), mdi_, &QMdiArea::closeAllSubWindows);

    QMenu* help = menuBar()->addMenu(tx("&Aiuto"));
    help->addAction(tx("Funzioni, costanti e unità…"), QKeySequence::HelpContents, this, [this] {
        auto* d = new ReferenceDialog(this);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->show();
    });
    help->addAction(tx("Controlla aggiornamenti…"), this, [this] { updates_->ask(); });
    help->addAction(tx("Informazioni su Singularity"), this, [this] {
        QMessageBox::about(this, tx("Singularity"),
                           QString(tx("<h3>Singularity %1</h3><p>Analisi, calcolo e grafici a colonne con unità di misura.</p>"
                                   "<p>Comprende l'analisi di impedenza (circuiti equivalenti, fit CNLS, Kramers-Kronig) "
                                   "e l'integrazione dei picchi di voltammetria.</p>"))
                               .arg(SINGULARITY_VERSION));
    });
}

// ---------------------------------------------------------------- windows

WorksheetWindow* MainWindow::activeSheetWindow() const {
    QMdiSubWindow* w = mdi_->activeSubWindow();
    if (w)
        if (auto* s = qobject_cast<WorksheetWindow*>(w->widget())) return s;
    return nullptr;
}

WorksheetWindow* MainWindow::lastSheetWindow() const {
    if (auto* s = activeSheetWindow()) return s;
    if (QMdiSubWindow* w = windows_.value(lastSheet_)) return qobject_cast<WorksheetWindow*>(w->widget());
    return nullptr;
}

GraphWindow* MainWindow::activeGraphWindow() const {
    QMdiSubWindow* w = mdi_->activeSubWindow();
    if (w)
        if (auto* g = qobject_cast<GraphWindow*>(w->widget())) return g;
    return nullptr;
}

WorksheetWindow* MainWindow::openSheet(quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) {
        mdi_->setActiveSubWindow(w);
        w->showNormal();
        return qobject_cast<WorksheetWindow*>(w->widget());
    }
    Worksheet* ws = project_->sheet(id);
    if (!ws) return nullptr;
    auto* sw = new WorksheetWindow(project_, id);
    connect(sw, &WorksheetWindow::plotRequested, this, [this](int style) { plotSelection(style); });
    connect(sw, &WorksheetWindow::statusMessage, this, &MainWindow::status);
    connect(sw, &WorksheetWindow::sheetRequested, this, &MainWindow::openSheet);
    QMdiSubWindow* sub = mdi_->addSubWindow(sw);
    sub->setAttribute(Qt::WA_DeleteOnClose);
    sub->setWindowTitle(qs(ws->name));
    sub->setWindowIcon(style()->standardIcon(QStyle::SP_FileDialogDetailedView));
    sub->resize(640, 480);
    windows_[id] = sub;
    connect(sub, &QObject::destroyed, this, [this, id, sub] {
        if (windows_.value(id) == sub) windows_.remove(id);  // not a window opened again meanwhile
    });
    sub->show();
    lastSheet_ = id;
    if (project_->isConstants(id)) status(tx("Una costante per riga: nome, valore (anche un calcolo, es. c_R*$T0), unità. Nelle formule si scrive $ e il nome, es. B/$area"));
    return sw;
}

GraphWindow* MainWindow::openGraph(quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) {
        mdi_->setActiveSubWindow(w);
        w->showNormal();
        return qobject_cast<GraphWindow*>(w->widget());
    }
    GraphSpec* g = project_->graph(id);
    if (!g) return nullptr;
    auto* gw = new GraphWindow(project_, id);
    QMdiSubWindow* sub = mdi_->addSubWindow(gw);
    sub->setAttribute(Qt::WA_DeleteOnClose);
    sub->setWindowTitle(g->name);
    sub->setWindowIcon(style()->standardIcon(QStyle::SP_DesktopIcon));
    sub->resize(680, 500);
    windows_[id] = sub;
    connect(sub, &QObject::destroyed, this, [this, id, sub] {
        if (windows_.value(id) == sub) windows_.remove(id);  // not a window opened again meanwhile
    });
    sub->show();
    gw->applySize();
    connect(gw, &GraphWindow::layoutRequested, this, [this](quint64 graph) { newLayout(graph); });
    return gw;
}

LayoutWindow* MainWindow::activeLayoutWindow() const {
    QMdiSubWindow* w = mdi_->activeSubWindow();
    return w ? qobject_cast<LayoutWindow*>(w->widget()) : nullptr;
}

NoteWindow* MainWindow::activeNoteWindow() const {
    QMdiSubWindow* w = mdi_->activeSubWindow();
    return w ? qobject_cast<NoteWindow*>(w->widget()) : nullptr;
}

void MainWindow::addWindow(quint64 id, QWidget* w, const QString& title, int icon, QSize size) {
    QMdiSubWindow* sub = mdi_->addSubWindow(w);
    sub->setAttribute(Qt::WA_DeleteOnClose);
    sub->setWindowTitle(title);
    sub->setWindowIcon(style()->standardIcon(static_cast<QStyle::StandardPixmap>(icon)));
    sub->resize(size);
    windows_[id] = sub;
    connect(sub, &QObject::destroyed, this, [this, id, sub] {
        if (windows_.value(id) == sub) windows_.remove(id);  // not a window opened again meanwhile
    });
    sub->show();
}

LayoutWindow* MainWindow::openLayout(quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) {
        mdi_->setActiveSubWindow(w);
        w->showNormal();
        return qobject_cast<LayoutWindow*>(w->widget());
    }
    LayoutSpec* l = project_->layout(id);
    if (!l) return nullptr;
    auto* lw = new LayoutWindow(project_, id);
    connect(lw, &LayoutWindow::graphRequested, this, &MainWindow::openGraph);
    addWindow(id, lw, l->name, QStyle::SP_FileDialogListView, {720, 640});
    return lw;
}

NoteWindow* MainWindow::openNote(quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) {
        mdi_->setActiveSubWindow(w);
        w->showNormal();
        return qobject_cast<NoteWindow*>(w->widget());
    }
    NoteSpec* n = project_->note(id);
    if (!n) return nullptr;
    auto* nw = new NoteWindow(project_, id);
    addWindow(id, nw, n->name, QStyle::SP_FileIcon, {460, 360});
    return nw;
}

ScriptWindow* MainWindow::activeScriptWindow() const {
    QMdiSubWindow* w = mdi_->activeSubWindow();
    return w ? qobject_cast<ScriptWindow*>(w->widget()) : nullptr;
}

ScriptWindow* MainWindow::openScript(quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) {
        mdi_->setActiveSubWindow(w);
        w->showNormal();
        return qobject_cast<ScriptWindow*>(w->widget());
    }
    const ScriptSpec* s = project_->script(id);
    if (!s) return nullptr;
    auto* sw = new ScriptWindow(this, id);
    addWindow(id, sw, s->name, QStyle::SP_FileIcon, {680, 560});
    windows_.value(id)->setWindowIcon(script::icon());
    return sw;
}

void MainWindow::newLayout(quint64 graph, bool ask) {
    LayoutSpec* l = project_->addLayout();
    if (project_->graph(graph)) {
        LayoutItem item;
        item.graph = graph;
        l->items.append(item);
    }
    const quint64 id = l->id;
    LayoutWindow* w = openLayout(id);
    if (!ask || w->properties()) return;
    // closed with Annulla: it was never made
    if (QMdiSubWindow* sub = windows_.value(id)) sub->close();
    project_->removeLayout(id);
}

void MainWindow::newNote() {
    NoteWindow* w = openNote(project_->addNote()->id);
    w->setFocus();
}

Calculator* MainWindow::openCalculator() {
    if (!calculator_) calculator_ = new Calculator(project_, this);
    calculator_->show();
    calculator_->raise();
    calculator_->activateWindow();
    return calculator_;
}

PeriodicTable* MainWindow::openPeriodicTable() {
    if (!elements_) {
        elements_ = new PeriodicTable(this);
        connect(elements_, &PeriodicTable::constantAsked, this, [this](const QString& name, double mass) {
            switch (project_->addConstant(name, mass, "g/mol")) {
                case Project::Added::Yes: elements_->tell(tx("Aggiunta al foglio Costanti. Nelle formule: $%1").arg(name)); break;
                case Project::Added::Same: elements_->tell(tx("$%1 è già nel foglio Costanti.").arg(name)); break;
                case Project::Added::Other: elements_->tell(tx("$%1 è già nel foglio Costanti con un altro valore: non l'ho cambiato.").arg(name)); break;
                case Project::Added::Refused: elements_->tell(tx("Il foglio Costanti non accetta il nome %1.").arg(name)); break;
            }
        });
    }
    elements_->show();
    elements_->raise();
    elements_->activateWindow();
    return elements_;
}

static QString analysisTitle(const AnalysisSpec& a) {
    return a.name + " — " + (a.kind == "eis" ? tx("Analisi di impedenza") : a.kind == "chrom" ? tx("Cromatografia") : a.kind == "chromtable" ? tx("Cromatografia da aree") : a.kind == "peaks" ? tx("Picchi") : tx("Integrazione picchi di voltammetria"));
}

QWidget* MainWindow::newAnalysis(const QString& kind, quint64 sheetId) {
    if (project_->isConstants(sheetId)) sheetId = 0;
    Worksheet* w = project_->sheet(sheetId);
    const QString on = w ? qs(w->name) : QString();
    AnalysisSpec* a = project_->addAnalysis(kind, ((kind == "eis" ? tx("Impedenza ") : kind == "chrom" ? tx("Cromatografia ") : kind == "chromtable" ? tx("Tabella cromatografia ") : kind == "peaks" ? tx("Picchi ") : tx("Voltammetria ")) + on).trimmed());
    if (w) a->state["sheet"] = QString::number(sheetId);
    return openAnalysis(a->id);
}

QWidget* MainWindow::makeView(const QString& kind, quint64 sheetId) {
    if (kind == "eis") return new EisWindow(this, sheetId);
    if (kind == "volt") return new VoltWindow(this, sheetId);
    if (kind == "chrom") return new ChromWindow(this, sheetId);
    if (kind == "peaks") return new PeaksWindow(this, sheetId);
    if (kind == "chromtable") return new ChromTableWindow(this);
    return nullptr;
}

QWidget* MainWindow::openAnalysis(quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) {
        mdi_->setActiveSubWindow(w);
        w->showNormal();
        return w->widget();
    }
    AnalysisSpec* a = project_->analysis(id);
    if (!a) return nullptr;
    const quint64 sheetId = a->state["sheet"].toString().toULongLong();
    QWidget* view = makeView(a->kind, sheetId);
    if (!view) {
        status(tx("Analisi di un tipo sconosciuto: serve una versione più recente di Singularity."));
        return nullptr;
    }
    auto* av = dynamic_cast<AnalysisView*>(view);
    if (a->state.size() > 1) av->restore(a->state);  // only the sheet: a new one
    a->state = av->state();
    QMdiSubWindow* sub = mdi_->addSubWindow(view);
    sub->setAttribute(Qt::WA_DeleteOnClose);
    sub->setWindowTitle(analysisTitle(*a));
    sub->setWindowIcon(style()->standardIcon(QStyle::SP_FileDialogContentsView));
    sub->resize(1180, 760);
    sub->installEventFilter(this);  // its state is taken when it closes
    windows_[id] = sub;
    connect(sub, &QObject::destroyed, this, [this, id, sub] {
        if (windows_.value(id) == sub) windows_.remove(id);  // not a window opened again meanwhile
    });
    sub->show();
    mdi_->setActiveSubWindow(sub);
    return view;
}

void MainWindow::syncAnalysis(quint64 id) {
    AnalysisSpec* a = project_->analysis(id);
    QMdiSubWindow* w = windows_.value(id);
    auto* av = a && w ? dynamic_cast<AnalysisView*>(w->widget()) : nullptr;
    if (!av) return;
    QJsonObject s = av->state();
    if (s == a->state) return;
    a->state = s;
    project_->setModified();
}

void MainWindow::syncAnalyses() {
    for (const auto& a : project_->analyses) syncAnalysis(a->id);
}

void MainWindow::analysisTouched(QWidget* w) {
    for (auto it = windows_.begin(); it != windows_.end(); ++it)
        if (it.value()->widget() == w) {
            syncAnalysis(it.key());
            return;
        }
}

bool MainWindow::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::Close)
        for (auto it = windows_.begin(); it != windows_.end(); ++it)
            if (it.value() == o) {
                syncAnalysis(it.key());
                windows_.erase(it);  // deleted later: opening the analysis again makes a new window
                break;
            }
    return QMainWindow::eventFilter(o, e);
}

GraphWindow* MainWindow::plotColumns(quint64 sheetId, const QList<int>& cols, SeriesStyle style, GraphWindow* into) {
    Worksheet* w = project_->sheet(sheetId);
    if (!w) return nullptr;
    QList<int> ys;
    int forcedX = -1;
    for (int c : cols) {
        if (c < 0 || c >= static_cast<int>(w->columns.size())) continue;
        const Column& col = w->columns[static_cast<size_t>(c)];
        if (col.kind != sing::ColumnKind::Number) continue;
        if (col.role == ColumnRole::X) {
            if (forcedX < 0) forcedX = c;
            continue;
        }
        if (col.role == ColumnRole::YErr || col.role == ColumnRole::XErr || col.role == ColumnRole::Label) continue;
        ys << c;
    }
    if (ys.isEmpty()) {
        // only X selected: plot every Y on its right
        if (forcedX >= 0)
            for (int c = forcedX + 1; c < static_cast<int>(w->columns.size()); ++c) {
                if (w->columns[static_cast<size_t>(c)].role == ColumnRole::X) break;
                if (w->columns[static_cast<size_t>(c)].role == ColumnRole::Y) ys << c;
            }
        if (ys.isEmpty()) {
            status(tx("Seleziona almeno una colonna Y da disegnare."));
            return nullptr;
        }
    }
    GraphSpec* g = into ? into->graph() : project_->addGraph();
    if (!g) return nullptr;
    LayerSpec& L = g->layers[0];
    for (int c : ys) {
        SeriesSpec s;
        s.sheet = sheetId;
        int xi = forcedX >= 0 ? forcedX : w->xFor(c);
        s.xCol = xi >= 0 ? w->columns[static_cast<size_t>(xi)].id : 0;
        s.yCol = w->columns[static_cast<size_t>(c)].id;
        // the errors are right after the Y, or that of X right after the X
        for (int from : {xi, c})
            for (int k = from + 1; from >= 0 && k < static_cast<int>(w->columns.size()); ++k) {
                const Column& e = w->columns[static_cast<size_t>(k)];
                if (e.role == ColumnRole::XErr) s.errXCol = e.id;
                else if (e.role == ColumnRole::YErr) from == c ? void(s.errCol = e.id) : void();
                else break;
            }
        s.style = style;
        if (style == SeriesStyle::LineSymbol) s.symbolEvery = 0;
        s.color = seriesColor(L.series.size());
        s.symbol = static_cast<SymbolShape>(L.series.size() % 6);
        L.series.append(s);
    }
    L.legend = L.series.size() > 1;
    if (into) {
        project_->notifyGraph(g->id);
        return into;
    }
    project_->notifyGraph(g->id);
    return openGraph(g->id);
}

void MainWindow::plotMap(bool space) {
    WorksheetWindow* sw = lastSheetWindow();
    const Worksheet* w = sw ? project_->sheet(sw->sheetId()) : nullptr;
    if (!w) return status(tx("Apri un foglio e seleziona le colonne da disegnare."));
    MapDialog dlg(*w, sw->selectedColumns(), this, space);
    if (dlg.exec() != QDialog::Accepted) return;
    GraphSpec* g = project_->addGraph();
    g->layers[0] = dlg.layer();
    project_->notifyGraph(g->id);
    openGraph(g->id);
}

void MainWindow::plotSelection(int style, bool addToActive) {
    if (style == static_cast<int>(SeriesStyle::Map)) return plotMap();
    if (style == WorksheetWindow::kInSpace) return plotMap(true);
    WorksheetWindow* s = lastSheetWindow();
    if (!s) {
        status(tx("Apri un foglio e seleziona le colonne da disegnare."));
        return;
    }
    GraphWindow* into = nullptr;
    if (addToActive) {
        for (QMdiSubWindow* w : mdi_->subWindowList(QMdiArea::ActivationHistoryOrder))
            if (auto* g = qobject_cast<GraphWindow*>(w->widget())) into = g;
        if (!into) {
            status(tx("Nessun grafico aperto a cui aggiungere le colonne."));
            return;
        }
    }
    plotColumns(s->sheetId(), s->selectedColumns(), static_cast<SeriesStyle>(style), into);
}

void MainWindow::makePdfReport() { PdfReportDialog(*this).exec(); }

void MainWindow::log(const QString& title, const QString& shown, bool record) {
    const QString html = theme::plain(shown);  // the report is on white paper
    if (record) {
        if (records_.size() >= 200) records_.removeFirst();
        records_.append({title, QDateTime::currentDateTime().toString("HH:mm:ss"), html});
    }
    log_->append(theme::html(QString(tx("<p><b>%1</b> <span style='color:#888'>%2</span><br>%3</p>"))
                     .arg(title.toHtmlEscaped(), QDateTime::currentDateTime().toString("HH:mm:ss"), html)));
    log_->verticalScrollBar();
}

void MainWindow::status(const QString& text) { statusBar()->showMessage(text, 8000); }

// ------------------------------------------------------------------ tree

void MainWindow::refreshTree() {
    tree_->clear();
    auto* sheets = new QTreeWidgetItem(tree_, {tx("Fogli")});
    auto* graphs = new QTreeWidgetItem(tree_, {tx("Grafici")});
    {
        const Worksheet* k = project_->constantsSheet();
        auto* it = new QTreeWidgetItem(sheets, {qs(k->name)});
        it->setData(0, kIdRole, QVariant::fromValue<quint64>(k->id));
        it->setData(0, kKindRole, 1);
        it->setIcon(0, style()->standardIcon(QStyle::SP_FileDialogDetailedView));
        it->setToolTip(0, tx("Le costanti del progetto: nome, valore e unità. Nelle formule: $nome"));
    }
    for (const auto& s : project_->sheets) {
        auto* it = new QTreeWidgetItem(sheets, {qs(s->name)});
        it->setData(0, kIdRole, QVariant::fromValue<quint64>(s->id));
        it->setData(0, kKindRole, 1);
        it->setIcon(0, style()->standardIcon(QStyle::SP_FileDialogDetailedView));
        if (QMdiSubWindow* w = windows_.value(s->id)) w->setWindowTitle(qs(s->name));
    }
    for (const auto& g : project_->graphs) {
        auto* it = new QTreeWidgetItem(graphs, {g->name});
        it->setData(0, kIdRole, QVariant::fromValue<quint64>(g->id));
        it->setData(0, kKindRole, 2);
        it->setIcon(0, style()->standardIcon(QStyle::SP_DesktopIcon));
        if (QMdiSubWindow* w = windows_.value(g->id)) w->setWindowTitle(g->name);
    }
    auto* analyses = new QTreeWidgetItem(tree_, {tx("Analisi")});
    for (const auto& a : project_->analyses) {
        auto* it = new QTreeWidgetItem(analyses, {a->name});
        it->setData(0, kIdRole, QVariant::fromValue<quint64>(a->id));
        it->setData(0, kKindRole, 3);
        it->setIcon(0, style()->standardIcon(QStyle::SP_FileDialogContentsView));
        if (QMdiSubWindow* w = windows_.value(a->id)) w->setWindowTitle(analysisTitle(*a));
    }
    auto* layouts = new QTreeWidgetItem(tree_, {tx("Layout")});
    auto* notes = new QTreeWidgetItem(tree_, {tx("Note")});
    auto* scripts = new QTreeWidgetItem(tree_, {tx("Script")});
    auto* presetItems = new QTreeWidgetItem(tree_, {tx("Preset")});
    auto add = [this](QTreeWidgetItem* group, quint64 id, const QString& name, int kind, QStyle::StandardPixmap icon) {
        auto* it = new QTreeWidgetItem(group, {name});
        it->setData(0, kIdRole, QVariant::fromValue<quint64>(id));
        it->setData(0, kKindRole, kind);
        it->setIcon(0, kind == 7 ? script::icon() : style()->standardIcon(icon));
        if (QMdiSubWindow* w = windows_.value(id)) w->setWindowTitle(name);
        return it;
    };
    for (const auto& l : project_->layouts) add(layouts, l->id, l->name, 4, QStyle::SP_FileDialogListView);
    for (const auto& n : project_->notes) add(notes, n->id, n->name, 5, QStyle::SP_FileIcon);
    for (const auto& s : project_->scripts) add(scripts, s->id, s->name, 7, QStyle::SP_FileIcon);
    for (const auto& s : project_->presets)
        add(presetItems, s->id, s->name, 6, s->kind == "graph" ? QStyle::SP_DesktopIcon : QStyle::SP_FileDialogListView)
            ->setToolTip(0, s->kind == "graph" ? tx("Preset per i grafici") : tx("Preset per i layout"));
    layouts->setData(0, kKindRole, -4);
    notes->setData(0, kKindRole, -5);
    presetItems->setData(0, kKindRole, -6);
    scripts->setData(0, kKindRole, -7);
    tree_->expandAll();
}

void MainWindow::treeMenu(const QPoint& pos) {
    QTreeWidgetItem* it = tree_->itemAt(pos);
    if (!it || !it->data(0, kKindRole).isValid()) return;
    quint64 id = it->data(0, kIdRole).toULongLong();
    int kind = it->data(0, kKindRole).toInt();
    QMenu m(this);
    if (kind < 0) {
        if (kind == -4) m.addAction(tx("Nuovo layout…"), this, [this] { newLayout(); });
        else if (kind == -5) m.addAction(tx("Nuova nota di testo"), this, &MainWindow::newNote);
        else if (kind == -7) m.addAction(tx("Nuovo script"), this, [this] { openScript(project_->addScript({}, script::example(0))->id); });
        else m.addAction(tx("Importa preset (.gsd)…"), this, [this] { presets::importFiles(project_, this); });
        m.exec(tree_->viewport()->mapToGlobal(pos));
        return;
    }
    if (kind == 6)
        m.addAction(tx("Esporta preset (.gsd)…"), this, [=, this] {
            if (const PresetSpec* s = project_->preset(id)) presets::exportFile(*s, this);
        });
    else
        m.addAction(tx("Apri"), this, [=, this] {
            if (kind == 1) openSheet(id);
            else if (kind == 2) openGraph(id);
            else if (kind == 3) openAnalysis(id);
            else if (kind == 4) openLayout(id);
            else if (kind == 7) openScript(id);
            else openNote(id);
        });
    if (kind == 3 && project_->analysis(id) && project_->analysis(id)->kind != "chromtable")
        m.addAction(tx("Ripeti su più fogli…"), this, [=, this] { batch::repeatAsking(*this, id); });
    if (project_->isConstants(id)) {
        m.exec(tree_->viewport()->mapToGlobal(pos));
        return;
    }
    m.addAction(tx("Rinomina…"), this, [=, this] {
        bool ok = false;
        QString n = QInputDialog::getText(this, tx("Rinomina"), tx("Nuovo nome:"), QLineEdit::Normal, it->text(0), &ok);
        if (ok && !project_->rename(id, n)) QMessageBox::warning(this, tx("Rinomina"), tx("Nome vuoto o già usato."));
    });
    m.addAction(tx("Elimina"), this, [=, this] {
        if (QMessageBox::question(this, tx("Elimina"), tx("Eliminare «") + it->text(0) + "»?") != QMessageBox::Yes) return;
        remove(kind, id);
    });
    m.exec(tree_->viewport()->mapToGlobal(pos));
}

void MainWindow::remove(int kind, quint64 id) {
    if (QMdiSubWindow* w = windows_.value(id)) w->close();
    if (kind == 1) project_->removeSheet(id);
    else if (kind == 2) project_->removeGraph(id);
    else if (kind == 3) project_->removeAnalysis(id);
    else if (kind == 4) project_->removeLayout(id);
    else if (kind == 5) project_->removeNote(id);
    else if (kind == 7) project_->removeScript(id);
    else project_->removePreset(id);
}

void MainWindow::setNote(quint64 id, const QString& text) {
    NoteSpec* n = project_->note(id);
    if (!n) return;
    if (QMdiSubWindow* w = windows_.value(id))
        if (auto* open = qobject_cast<NoteWindow*>(w->widget())) {
            // as if typed: it can be undone there
            QTextCursor c(open->document());
            c.select(QTextCursor::Document);
            c.insertText(text);
        }
    n->text = text;
    project_->setModified();
}

std::shared_ptr<QStringList> MainWindow::quietly() {
    auto list = std::make_shared<QStringList>();
    quiet_ = list;
    return list;
}

// ------------------------------------------------------------------ files

void MainWindow::updateTitle() {
    QString n = project_->filePath.isEmpty() ? tx("Senza titolo") : QFileInfo(project_->filePath).completeBaseName();
    setWindowTitle(QString(tx("%1%2 — Singularity %3")).arg(n, project_->isModified() ? " *" : "", SINGULARITY_VERSION));
}

bool MainWindow::maybeSave() {
    syncAnalyses();
    if (!project_->isModified()) return true;
    auto r = QMessageBox::question(this, tx("Singularity"), tx("Il progetto è stato modificato. Salvarlo?"),
                                   QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Cancel) return false;
    if (r == QMessageBox::Save) return save(false);
    return true;
}

bool MainWindow::save(bool as) {
    QString path = project_->filePath;
    if (as || path.isEmpty()) {
        QSettings st;
        path = QFileDialog::getSaveFileName(this, tx("Salva progetto"), st.value("projectDir").toString() + "/progetto.sgp",
                                            tx("Progetto Singularity (*.sgp)"));
        if (path.isEmpty()) return false;
        if (!path.endsWith(".sgp", Qt::CaseInsensitive)) path += ".sgp";
        st.setValue("projectDir", QFileInfo(path).absolutePath());
    }
    QString err;
    if (!saveTo(path, &err)) {
        QMessageBox::warning(this, tx("Salva"), err);
        return false;
    }
    return true;
}

bool MainWindow::saveTo(const QString& path, QString* err) {
    if (!project_->save(path, err)) return false;
    for (const auto& s : project_->scripts)
        if (s->trusted) script::remember(s->text);  // opened again it is still the user's own
    updateTitle();
    addRecent(path);
    status(tx("Progetto salvato in ") + path);
    return true;
}

void MainWindow::newProject() {
    if (!maybeSave()) return;
    mdi_->closeAllSubWindows();
    windows_.clear();  // they are deleted later: a window of the next project may have the same number
    project_->clear();
    records_.clear();
    Worksheet* w = project_->addSheet();
    w->addColumn(ColumnRole::X);
    w->addColumn(ColumnRole::Y);
    project_->setModified(false);
    openSheet(w->id);
    updateTitle();
}

void MainWindow::openProject() {
    if (!maybeSave()) return;
    QSettings st;
    QString path = QFileDialog::getOpenFileName(this, tx("Apri progetto"), st.value("projectDir").toString(),
                                                tx("Progetto Singularity (*.sgp);;Tutti i file (*)"));
    if (path.isEmpty()) return;
    st.setValue("projectDir", QFileInfo(path).absolutePath());
    openFile(path);
}

bool MainWindow::openFile(const QString& path) {
    if (path.endsWith(".gsd", Qt::CaseInsensitive)) return presets::importFile(project_, path, this);
    if (!path.endsWith(".sgp", Qt::CaseInsensitive)) return importFiles({path}) > 0;
    mdi_->closeAllSubWindows();
    windows_.clear();  // they are deleted later: a window of the next project may have the same number
    QString err;
    if (!project_->load(path, &err)) {
        const bool modified = project_->isModified();
        openWindows();  // the project of before is still there
        if (!modified) project_->setModified(false);
        QMessageBox::warning(this, tx("Apri"), err);
        return false;
    }
    records_.clear();
    openWindows();
    project_->setModified(false);  // opening a window is no change
    updateTitle();
    addRecent(path);
    return true;
}

void MainWindow::openWindows() {
    for (const auto& a : project_->analyses) openAnalysis(a->id);  // first: sheets and graphs stay in front
    for (const auto& s : project_->sheets) openSheet(s->id);
    for (const auto& n : project_->notes) openNote(n->id);
    for (const auto& s : project_->scripts) openScript(s->id);
    for (const auto& g : project_->graphs) openGraph(g->id);
    for (const auto& l : project_->layouts) openLayout(l->id);
}

bool MainWindow::openAsking(const QString& path) {
    if (path.endsWith(".sgp", Qt::CaseInsensitive)) {
        if (!QFileInfo::exists(path)) {
            QMessageBox::warning(this, tx("Apri"), QString(tx("Il file non c'è più:\n%1")).arg(path));
            return false;
        }
        if (!maybeSave()) return false;
    }
    return openFile(path);
}

// ------------------------------------------------------------ dropped files

namespace {
QStringList droppedFiles(const QMimeData* m) {
    QStringList out;
    for (const QUrl& u : m->urls())
        if (u.isLocalFile() && QFileInfo(u.toLocalFile()).isFile()) out << u.toLocalFile();
    return out;
}
}  // namespace

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    if (!droppedFiles(e->mimeData()).isEmpty()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* e) {
    const QStringList paths = droppedFiles(e->mimeData());
    if (paths.isEmpty()) return;
    e->acceptProposedAction();
    // later: the program they come from waits for the end of this event
    QTimer::singleShot(0, this, [this, paths] {
        raise();
        activateWindow();
        openDropped(paths);
    });
}

void MainWindow::openDropped(const QStringList& paths) {
    // a project first: the data go into it
    QStringList projects, others;
    for (const QString& p : paths) (p.endsWith(".sgp", Qt::CaseInsensitive) ? projects : others) << p;
    if (!projects.isEmpty() && !openAsking(projects.first())) return;
    if (projects.size() > 1) status(tx("Si apre un progetto alla volta: aperto solo il primo."));
    QStringList data;
    for (const QString& p : others) {
        if (p.endsWith(".gsd", Qt::CaseInsensitive)) openFile(p);
        else data << p;
    }
    importFiles(data);
}

// ------------------------------------------------------------ recent projects

QStringList MainWindow::recentProjects() const {
    return recentKey_.isEmpty() ? QStringList() : QSettings().value(recentKey_).toStringList();
}

void MainWindow::setRecent(const QStringList& paths) {
    if (recentKey_.isEmpty()) return;
    QSettings().setValue(recentKey_, paths);
    fillRecent();
}

void MainWindow::addRecent(const QString& path) {
    QStringList all = recentProjects();
    const QString p = QFileInfo(path).absoluteFilePath();
    all.removeAll(p);
    all.prepend(p);
    setRecent(all.mid(0, 10));
}

void MainWindow::fillRecent() {
    recent_->clear();
    const QStringList all = recentProjects();
    for (const QString& p : all) {
        const QFileInfo i(p);
        QString text = i.completeBaseName() + QString::fromUtf8("  —  ") + QDir::toNativeSeparators(i.absolutePath());
        QAction* a = recent_->addAction(text.replace('&', "&&"));
        a->setMenuRole(QAction::NoRole);
        // later: the menu is made again
        connect(a, &QAction::triggered, this, [this, p] {
            QTimer::singleShot(0, this, [this, p] {
                if (!openAsking(p) && !QFileInfo::exists(p)) {
                    QStringList rest = recentProjects();
                    rest.removeAll(p);
                    setRecent(rest);
                }
            });
        });
    }
    recent_->addSeparator();
    QAction* none = recent_->addAction(all.isEmpty() ? tx("Nessun progetto recente") : tx("Svuota l'elenco"));
    none->setEnabled(!all.isEmpty());
    connect(none, &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { setRecent({}); }); });
}

// ------------------------------------------------- the copy kept while working

void MainWindow::startSession(const QString& recoveryFolder, const QString& recentKey) {
    recovery_ = std::make_unique<Recovery>(recoveryFolder);
    recentKey_ = recentKey;
    fillRecent();
    if (!autosaveTimer_) {
        autosaveTimer_ = new QTimer(this);
        autosaveTimer_->setSingleShot(true);
        connect(autosaveTimer_, &QTimer::timeout, this, [this] {
            if (QApplication::mouseButtons() != Qt::NoButton) return autosaveTimer_->start(2000);  // not during a drag
            QElapsedTimer took;
            took.start();
            autosave();
            // a big project takes longer to write: less often
            autosaveTimer_->start(std::max<int>(60000, static_cast<int>(std::min<qint64>(took.elapsed(), 6000) * 100)));
        });
    }
    autosaveTimer_->start(60000);
}

void MainWindow::autosave() {
    if (!recovery_) return;
    syncAnalyses();
    if (!project_->isModified() || project_->revision() == copiedRevision_) return;
    QString err;
    const bool good = recovery_->write(*project_, &err);
    if (good) copiedRevision_ = project_->revision();
    else if (!copyFailed_) status(tx("Salvataggio automatico non riuscito: ") + err);
    copyFailed_ = !good;
}

void MainWindow::offerRecovery() {
    if (!recovery_) return;
    const QList<Recovery::Found> all = recovery_->found();
    if (all.isEmpty()) return;
    const Recovery::Found f = all.first();
    const QString name = f.original.isEmpty() ? tx("Senza titolo") : QFileInfo(f.original).completeBaseName();
    QString text = QString(tx("Singularity si è chiuso senza salvare il progetto «%1».\nC'è una copia automatica del %2."))
                       .arg(name, QLocale().toString(f.when, QLocale::ShortFormat));
    if (all.size() > 1) text += "\n\n" + QString(tx("Altre copie da recuperare: %1. Saranno proposte ai prossimi avvii.")).arg(all.size() - 1);
    QMessageBox box(QMessageBox::Question, tx("Recupero del progetto"), text, QMessageBox::NoButton, this);
    box.setObjectName("recoveryBox");
    box.setInformativeText(tx("Recuperandola, il file salvato resta com'è finché non salvi."));
    QPushButton* yes = box.addButton(tx("Recupera"), QMessageBox::AcceptRole);
    QPushButton* no = box.addButton(tx("Elimina la copia"), QMessageBox::DestructiveRole);
    QPushButton* later = box.addButton(tx("Decidi dopo"), QMessageBox::RejectRole);
    box.setDefaultButton(yes);
    box.setEscapeButton(later);
    box.exec();
    if (box.clickedButton() == no) return Recovery::remove(f);
    if (box.clickedButton() != yes || !maybeSave()) return;
    const QString key = std::exchange(recentKey_, QString());  // the copy is no recent project
    const bool opened = openFile(f.path);
    recentKey_ = key;
    if (!opened) return;
    project_->filePath = f.original;
    project_->setModified();
    updateTitle();
    // the old copy goes only when this session has its own
    QString err;
    if (recovery_->write(*project_, &err)) {
        copiedRevision_ = project_->revision();
        Recovery::remove(f);
    }
    status(QString(tx("Recuperato «%1»: salvalo per conservarlo.")).arg(name));
}

void MainWindow::importData() {
    QSettings st;
    QStringList paths = QFileDialog::getOpenFileNames(this, tx("Importa dati"), st.value("importDir").toString(),
                                                      tx("Testo, CSV ed Excel (*.txt *.csv *.dat *.tsv *.mpt *.z *.dta *.xlsx *.xlsm);;Tutti i file (*)"));
    if (paths.isEmpty()) return;
    st.setValue("importDir", QFileInfo(paths.first()).absolutePath());
    importFiles(paths);
}

int MainWindow::importFiles(const QStringList& paths) {
    int made = 0, quiet = 0, left = static_cast<int>(paths.size());
    struct Job {
        QString path;
        int sheet = -1;  // one more sheet of a workbook already seen
    };
    QList<Job> jobs;
    for (const QString& p : paths) jobs << Job{p};
    std::optional<ImportChoices> forFiles, forSheets;
    std::shared_ptr<Workbook> book;  // not read again for each sheet
    auto others = [&](const QString& path, const ImportChoices& c, int done) {
        if (!c.allSheets) return;
        QString err;
        book = Workbook::open(path, &err);
        for (int k = book ? static_cast<int>(book->sheets().size()) - 1 : -1; k >= 0; --k)
            if (k != done && sing::tableFromCells(book->cells(k), '.', 0).ok) jobs.prepend({path, k});  // not the empty ones
        forSheets = c;
        forSheets->allSheets = false;
    };
    while (!jobs.isEmpty()) {
        const Job j = jobs.takeFirst();
        if (j.sheet < 0) --left;
        QString why;
        if (const auto& same = j.sheet < 0 ? forFiles : forSheets) {
            ImportedFile f;
            if (ImportDialog::apply(j.path, *same, f, &why, j.sheet)) {
                addImported(j.path, f);
                ++made;
                ++quiet;
                if (j.sheet < 0) others(j.path, ImportChoices(*same), f.sheetIndex);
                continue;
            }
        }
        ImportDialog dlg(j.path, this, j.sheet < 0 ? left : -1, why, j.sheet);
        if (dlg.exec() != QDialog::Accepted) continue;
        openSheet(addImported(j.path, dlg.imported())->id);
        ++made;
        const ImportChoices c = dlg.choices();
        if (dlg.forAll()) forFiles = c;
        others(j.path, c, c.sheetIndex);
    }
    // tens of windows would be in the way
    if (quiet) status(QString(tx("Importati %1 fogli: si aprono dal navigatore.")).arg(made));
    return made;
}

Worksheet* MainWindow::addImported(const QString& path, const ImportedFile& f) {
    const sing::ImportResult& r = f.table;
    const std::vector<ColumnRole>& roles = f.roles;
    Worksheet* w = project_->addSheet((QFileInfo(path).completeBaseName() + " " + f.sheet).trimmed());
    for (size_t k = 0; k < r.columns.size(); ++k) {
        const auto& ic = r.columns[k];
        ColumnRole role = k < roles.size() ? roles[k] : (k == 0 ? ColumnRole::X : ColumnRole::Y);
        Column& c = w->addColumn(role, ic.longName, ic.unit);
        c.unitAuto = false;
        c.comment = ic.note;
        if (!ic.text.empty()) {
            c.role = ColumnRole::Label;
            c.kind = sing::ColumnKind::Text;
            c.text = ic.text;
        } else if (role == ColumnRole::Label) {
            // labels keep the numbers as text
            c.kind = sing::ColumnKind::Text;
            for (double v : ic.data) c.text.push_back(std::isnan(v) ? "" : ss(QString::number(v, 'g', 12)));
        } else {
            c.data = ic.data;
            while (!c.data.empty() && std::isnan(c.data.back())) c.data.pop_back();  // shorter than the others
        }
    }
    if (!r.header.empty()) {
        QStringList h;
        for (const auto& l : r.header) h << qs(l);
        if (w->columns[0].comment.empty()) w->columns[0].comment = ss(QFileInfo(path).fileName());
    }
    w->recalc();
    project_->setModified();
    emit project_->sheetChanged(w->id);
    log(tx("Importato ") + QFileInfo(path).fileName(),
        QString(tx("%1 colonne, %2 righe nel foglio «%3».")).arg(r.columns.size()).arg(w->rowCount()).arg(qs(w->name)), false);
    return w;
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!maybeSave()) return e->ignore();
    if (recovery_) recovery_->clear();
    e->accept();
}
