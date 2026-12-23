#include "app/Script.h"

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>
#include <QLocale>
#include <QSet>
#include <algorithm>
#include <cmath>

#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Mcp.h"
#include "app/Theme.h"
#include "app/WorksheetWindow.h"

namespace script {

// =================================================================== python

namespace {
bool remember_ = false;
std::optional<Python> best_;  // looked for once
constexpr int kOldest = 8;    // Python 3.8
}  // namespace

QStringList candidates() {
    QStringList out;
    auto add = [&out](const QString& p) {
        const QFileInfo f(p);
        if (f.isFile() && f.isExecutable() && f.size() > 0 && !out.contains(p)) out << p;
    };
    const QString home = QDir::homePath();
#ifdef Q_OS_WIN
    const QStringList names{"python.exe"};
    // the entries of the Store are empty files that open the shop
    for (const QString& d : qEnvironmentVariable("PATH").split(';', Qt::SkipEmptyParts))
        if (!d.contains("WindowsApps", Qt::CaseInsensitive)) add(QDir::fromNativeSeparators(d) + "/python.exe");
    const QStringList roots{QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA")) + "/Programs/Python", "C:/", QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles"))};
    for (const QString& r : roots) {
        QStringList found = QDir(r).entryList({"Python3*"}, QDir::Dirs | QDir::NoDotAndDotDot);
        std::sort(found.begin(), found.end(), [](const QString& a, const QString& b) { return a.size() != b.size() ? a.size() > b.size() : a > b; });
        for (const QString& f : found) add(r + (r.endsWith('/') ? "" : "/") + f + "/python.exe");
    }
    for (const char* c : {"/miniconda3", "/anaconda3", "/miniforge3"}) add(home + c + "/python.exe");
#else
    QStringList dirs = qEnvironmentVariable("PATH").split(':', Qt::SkipEmptyParts);
#ifdef Q_OS_MACOS
    // a program opened from the Finder has a short PATH
    dirs << "/Library/Frameworks/Python.framework/Versions/Current/bin" << "/opt/homebrew/bin" << "/usr/local/bin";
#endif
    dirs << home + "/miniconda3/bin" << home + "/anaconda3/bin" << home + "/miniforge3/bin" << "/opt/miniconda3/bin" << "/opt/anaconda3/bin" << home + "/.pyenv/shims" << home + "/.local/bin" << "/usr/bin";
    for (const QString& d : dirs) {
#ifdef Q_OS_MACOS
        // without Apple's tools this one only offers to install them
        if (d == "/usr/bin" && !QFileInfo::exists("/Library/Developer/CommandLineTools/usr/bin/python3") && !QFileInfo::exists("/Applications/Xcode.app")) continue;
#endif
        add(d + "/python3");
    }
#endif
    return out;
}

namespace {
QProcessEnvironment environment() {
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    // of the AppImage, not of the Python of the system
    if (e.contains("APPIMAGE"))
        for (const char* k : {"LD_LIBRARY_PATH", "PYTHONHOME", "PYTHONPATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML2_IMPORT_PATH"}) e.remove(k);
    e.insert("PYTHONUTF8", "1");
    e.insert("PYTHONDONTWRITEBYTECODE", "1");
    return e;
}
}  // namespace

QVector<Python> examine(const QStringList& paths) {
    static const char* ask =
        "import sys,importlib.util as u\n"
        "print('%d.%d.%d'%sys.version_info[:3])\n"
        "print(', '.join(m for m in ('numpy','scipy','pandas','matplotlib') if u.find_spec(m)))";
    std::vector<std::unique_ptr<QProcess>> all;
    for (const QString& p : paths) {
        auto q = std::make_unique<QProcess>();
        q->setProcessEnvironment(environment());
        q->setStandardInputFile(QProcess::nullDevice());
        q->start(p, {"-c", ask});
        all.push_back(std::move(q));
    }
    QElapsedTimer t;
    t.start();
    QVector<Python> out;
    for (size_t k = 0; k < all.size(); ++k) {
        Python p{paths[static_cast<int>(k)], {}, {}, false};
        if (all[k]->waitForFinished(static_cast<int>(std::max<qint64>(50, 8000 - t.elapsed()))) && all[k]->exitCode() == 0) {
            const QStringList l = QString::fromUtf8(all[k]->readAllStandardOutput()).split('\n');
            p.version = l.value(0).trimmed();
            p.modules = l.value(1).trimmed();
            const QStringList v = p.version.split('.');
            p.ok = v.value(0).toInt() == 3 && v.value(1).toInt() >= kOldest;
        } else {
            all[k]->kill();
            all[k]->waitForFinished(500);
        }
        out << p;
    }
    return out;
}

Python current() {
    QString chosen = qEnvironmentVariable("SINGULARITY_PYTHON");
    if (chosen.isEmpty()) chosen = QSettings().value("script/python").toString();
    if (best_ && (chosen.isEmpty() || best_->path == chosen)) return *best_;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    Python found;
    if (!chosen.isEmpty()) found = examine({chosen}).first();
    if (!found.ok && chosen.isEmpty()) {
        // the first one that has numpy, or the first one
        for (const Python& p : examine(candidates())) {
            if (!p.ok) continue;
            if (!found.ok || (!found.modules.contains("numpy") && p.modules.contains("numpy"))) found = p;
        }
    }
    QApplication::restoreOverrideCursor();
    if (found.ok) best_ = found;
    return found;
}

void choose(const QString& path) {
    best_.reset();
    if (path.isEmpty()) QSettings().remove("script/python");
    else QSettings().setValue("script/python", path);
}

// ==================================================================== trust

namespace {
QString mark(const QString& text) { return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex()); }
}  // namespace

void setRemember(bool on) { remember_ = on; }

void remember(const QString& text) {
    if (!remember_) return;
    QSettings st;
    QStringList all = st.value("script/known").toStringList();
    const QString m = mark(text);
    if (!all.isEmpty() && all.last() == m) return;
    all.removeAll(m);
    all << m;
    while (all.size() > 500) all.removeFirst();
    st.setValue("script/known", all);
}

bool known(const QString& text) { return remember_ && QSettings().value("script/known").toStringList().contains(mark(text)); }

// =================================================================== runner

Runner::Runner(MainWindow* mw, QObject* parent) : QObject(parent), mw_(mw) {
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &Runner::serve);
}

Runner::~Runner() {
    if (!process_) return;
    process_->disconnect(this);
    process_->kill();
    process_->waitForFinished(1000);
}

bool Runner::start(const Python& python, const QString& name, const QString& text, QString* err) {
    if (process_) return false;
    folder_ = std::make_unique<QTemporaryDir>();
    auto put = [this](const QString& file, const QByteArray& bytes) {
        QFile f(folder_->filePath(file));
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    };
    QFile module(":/python/singularity.py");
    if (!folder_->isValid() || !module.open(QIODevice::ReadOnly) || !put("singularity.py", module.readAll()) || !put("_script.py", text.toUtf8()) ||
        !put("_start.py", "import singularity\nsingularity._main()\n")) {
        *err = tx("Impossibile scrivere ") + folder_->path();
        return false;
    }
    const QString project = mw_->project()->filePath.isEmpty() ? QString() : QFileInfo(mw_->project()->filePath).absolutePath();
    process_ = new QProcess(this);
    process_->setProcessEnvironment(environment());
    process_->setWorkingDirectory(project.isEmpty() ? QDir::homePath() : project);
    got_.clear();
    asked_.reset();
    stopped_ = false;
    connect(process_, &QProcess::readyReadStandardOutput, this, &Runner::read);
    connect(process_, &QProcess::readyReadStandardError, this, [this] { emit printed(QString::fromUtf8(process_->readAllStandardError()).remove('\r'), true); });
    connect(process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) { ended(code, how == QProcess::CrashExit); });
    clock_.start();
    process_->start(python.path, {"-u", folder_->filePath("_start.py"), folder_->filePath("_script.py"), name, project});
    if (!process_->waitForStarted(5000)) {
        *err = process_->errorString();
        process_->disconnect(this);
        process_->deleteLater();
        process_ = nullptr;
        return false;
    }
    return true;
}

void Runner::stop() {
    if (!process_) return;
    stopped_ = true;
    asked_.reset();
    process_->kill();
}

void Runner::ended(int code, bool crashed) {
    if (!process_) return;
    read();  // what was still in the pipe
    if (const QByteArray left = process_->readAllStandardError(); !left.isEmpty()) emit printed(QString::fromUtf8(left).remove('\r'), true);
    process_->disconnect(this);
    process_->deleteLater();
    process_ = nullptr;
    asked_.reset();
    folder_.reset();
    emit finished(crashed && !code ? 1 : code, stopped_, clock_.elapsed() / 1000.0);
}

void Runner::read() {
    if (!process_) return;
    got_ += process_->readAllStandardOutput();
    qsizetype from = 0;
    for (qsizetype end; (end = got_.indexOf('\n', from)) >= 0; from = end + 1) {
        const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromRawData(got_.constData() + from, end - from)).object();
        if (o.contains("out")) emit printed(o["out"].toString(), false);
        else if (o.contains("err")) emit printed(o["err"].toString(), true);
        else if (o.contains("line")) emit failedAt(o["line"].toInt());
        else if (o.contains("call")) {
            asked_ = o;
            retry_.start(0);
        }
    }
    got_.remove(0, from);
}

// What only scripts need.
QJsonObject Runner::own(const QString& name, const QJsonObject& args, bool& mine) {
    mine = true;
    Project* p = mw_->project();
    if (name == "_names") {
        QJsonArray sheets, graphs;
        for (const auto& s : p->sheets) sheets.append(qs(s->name));
        for (const auto& g : p->graphs) graphs.append(g->name);
        const WorksheetWindow* w = mw_->lastSheetWindow();
        const sing::Worksheet* s = w ? p->sheet(w->sheetId()) : p->sheets.empty() ? nullptr : p->sheets.front().get();
        return {{"names", QJsonObject{{"sheets", sheets}, {"graphs", graphs}, {"current", s ? qs(s->name) : QString()}}}};
    }
    if (name == "_constants") {
        QJsonObject all;
        for (const auto& c : p->constants())
            if (!c.name.empty() && std::isfinite(c.value)) all[qs(c.name)] = QJsonArray{c.value, qs(c.unit)};
        return {{"constants", all}};
    }
    if (name == "_log") {
        mw_->log(args["title"].toString(), args["text"].toString().toHtmlEscaped().replace("\n", "<br>"));
        return {{"done", true}};
    }
    mine = false;
    return {};
}

void Runner::serve() {
    if (!process_ || !asked_) return;
    // not under a box that is open, nor inside another tool
    if (mcp::busy() || QApplication::activeModalWidget() || QApplication::activePopupWidget()) return retry_.start(50);
    const QJsonObject q = *asked_;
    asked_.reset();
    const QString name = q["call"].toString();
    const QJsonObject args = q["arguments"].toObject();
    bool mine = false;
    QJsonObject answer = own(name, args, mine);
    if (!mine) {
        const QPointer<Runner> here(this);  // its window can be closed during a long analysis
        const mcp::Reply r = mcp::run(*mw_, name, args);
        if (!here || !process_) return;
        answer = {{"text", r.text}, {"error", r.error}};
        if (!r.image.isNull()) {
            QByteArray png;
            QBuffer b(&png);
            b.open(QIODevice::WriteOnly);
            r.image.save(&b, "PNG");
            answer["image"] = QString::fromLatin1(png.toBase64());
        }
    }
    process_->write(QJsonDocument(answer).toJson(QJsonDocument::Compact) + "\n");
}

// =================================================================== editor

Highlighter::Highlighter(QTextDocument* d) : QSyntaxHighlighter(d) {}

void Highlighter::highlightBlock(const QString& text) {
    static const QRegularExpression token(
        R"((#.*)|([rRbBfFuU]{0,2}(?:"""|'''))|([rRbBfFuU]{0,2}"(?:[^"\\]|\\.)*"?|[rRbBfFuU]{0,2}'(?:[^'\\]|\\.)*'?)|(\b(?:0[xX][0-9a-fA-F_]+|\d[\d_]*\.?\d*(?:[eE][+-]?\d+)?j?)\b)|(@?\b[A-Za-z_]\w*\b))");
    static const QSet<QString> words{"False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for",
                                     "from", "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield"};
    auto paint = [this](qsizetype at, qsizetype n, const QColor& c, bool bold = false) {
        QTextCharFormat f;
        f.setForeground(c);
        if (bold) f.setFontWeight(QFont::DemiBold);
        setFormat(static_cast<int>(at), static_cast<int>(n), f);
    };
    const bool dark = theme::dark();
    const QColor string = dark ? QColor(126, 200, 140) : QColor(20, 120, 60), comment = dark ? QColor(150, 150, 150) : QColor(120, 120, 120), number = dark ? QColor(240, 170, 90) : QColor(170, 90, 0),
                 keyword = dark ? QColor(120, 170, 255) : QColor(30, 80, 180), name = dark ? QColor(205, 150, 235) : QColor(120, 40, 150);
    // 1, 2: inside a text of three quotes, " or '
    qsizetype at = 0;
    setCurrentBlockState(0);
    auto upTo = [&](qsizetype start, qsizetype from, int kind) {
        const qsizetype end = text.indexOf(kind == 1 ? "\"\"\"" : "'''", from);
        if (end < 0) {
            setCurrentBlockState(kind);
            paint(start, text.size() - start, string);
            return text.size();
        }
        paint(start, end + 3 - start, string);
        return end + 3;
    };
    if (previousBlockState() > 0) at = upTo(0, 0, previousBlockState());
    bool afterDef = false;
    while (at < text.size()) {
        const auto m = token.match(text, at);
        if (!m.hasMatch()) break;
        const qsizetype s = m.capturedStart(), n = m.capturedLength();
        at = s + n;
        if (m.hasCaptured(1)) paint(s, n, comment);
        else if (m.hasCaptured(2)) at = upTo(s, at, m.captured(2).endsWith('"') ? 1 : 2);
        else if (m.hasCaptured(3)) paint(s, n, string);
        else if (m.hasCaptured(4)) paint(s, n, number);
        else if (m.hasCaptured(5)) {
            const QString w = m.captured(5);
            if (words.contains(w)) paint(s, n, keyword, true);
            else if (afterDef || w.startsWith('@') || w == "sg") paint(s, n, name);
            afterDef = w == "def" || w == "class";
        }
    }
}

namespace {
QFont mono() {
#ifdef Q_OS_MACOS
    QFont f("Menlo");
#else
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#endif
    f.setPointSize(QApplication::font().pointSize());
    return f;
}

class Numbers : public QWidget {
public:
    explicit Numbers(Editor* e) : QWidget(e), editor_(e) {}

protected:
    void paintEvent(QPaintEvent* e) override { editor_->paintNumbers(e); }

private:
    Editor* editor_;
};
}  // namespace

Editor::Editor(QWidget* parent) : QPlainTextEdit(parent), numbers_(new Numbers(this)), colours_(new Highlighter(document())) {
    setFont(mono());
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabStopDistance(4 * fontMetrics().horizontalAdvance(' '));
    setFrameShape(QFrame::NoFrame);
    auto margin = [this] { setViewportMargins(numbersWidth(), 0, 0, 0); };
    connect(this, &QPlainTextEdit::blockCountChanged, this, margin);
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect& r, int dy) {
        if (dy) numbers_->scroll(0, dy);
        else numbers_->update(0, r.y(), numbers_->width(), r.height());
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &Editor::highlightLine);
    connect(theme::notifier(), &theme::Notifier::changed, this, [this] {
        colours_->rehighlight();
        highlightLine();
    });
    margin();
    highlightLine();
}

int Editor::numbersWidth() const { return 14 + fontMetrics().horizontalAdvance('9') * std::max(3, static_cast<int>(QString::number(blockCount()).size())); }

void Editor::resizeEvent(QResizeEvent* e) {
    QPlainTextEdit::resizeEvent(e);
    const QRect r = contentsRect();
    numbers_->setGeometry(r.left(), r.top(), numbersWidth(), r.height());
}

void Editor::paintNumbers(QPaintEvent* e) {
    QPainter p(numbers_);
    p.fillRect(e->rect(), palette().color(QPalette::AlternateBase));
    p.setFont(font());
    QTextBlock b = firstVisibleBlock();
    qreal top = blockBoundingGeometry(b).translated(contentOffset()).top();
    for (; b.isValid() && top <= e->rect().bottom(); b = b.next()) {
        const qreal h = blockBoundingRect(b).height();
        const int n = b.blockNumber() + 1;
        p.setPen(theme::tint(n == error_ ? QColor(180, 0, 0) : QColor(140, 140, 140)));
        p.drawText(QRectF(0, top, numbers_->width() - 7, h), Qt::AlignRight | Qt::AlignVCenter, QString::number(n));
        top += h;
    }
}

void Editor::highlightLine() {
    QList<QTextEdit::ExtraSelection> all;
    auto line = [&](const QTextCursor& c, QColor back) {
        QTextEdit::ExtraSelection s;
        s.format.setBackground(back);
        s.format.setProperty(QTextFormat::FullWidthSelection, true);
        s.cursor = c;
        s.cursor.clearSelection();
        all << s;
    };
    QColor soft = palette().color(QPalette::Highlight);
    soft.setAlpha(22);
    line(textCursor(), soft);
    if (const QTextBlock b = document()->findBlockByNumber(error_ - 1); error_ > 0 && b.isValid()) line(QTextCursor(b), QColor(220, 40, 40, 50));
    setExtraSelections(all);
}

void Editor::markError(int n) {
    error_ = n;
    if (const QTextBlock b = document()->findBlockByNumber(n - 1); n > 0 && b.isValid()) {
        setTextCursor(QTextCursor(b));
        ensureCursorVisible();
    }
    highlightLine();
    numbers_->update();
}

void Editor::shiftLines(bool right) {
    QTextCursor c = textCursor();
    const int first = document()->findBlock(c.selectionStart()).blockNumber();
    const QTextBlock end = document()->findBlock(c.selectionEnd());
    const int last = end.blockNumber() - (end.blockNumber() > first && c.selectionEnd() == end.position() ? 1 : 0);
    c.beginEditBlock();
    for (int k = first; k <= last; ++k) {
        QTextCursor l(document()->findBlockByNumber(k));
        if (right) {
            l.insertText("    ");
            continue;
        }
        const QString t = l.block().text();
        int n = 0;
        while (n < 4 && n < t.size() && t[n] == ' ') ++n;
        if (!n && t.startsWith('\t')) n = 1;
        l.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, n);
        l.removeSelectedText();
    }
    c.endEditBlock();
}

void Editor::toggleComment() {
    QTextCursor c = textCursor();
    const int first = document()->findBlock(c.selectionStart()).blockNumber(), last = document()->findBlock(c.selectionEnd()).blockNumber();
    bool all = true;
    for (int k = first; k <= last; ++k) {
        const QString t = document()->findBlockByNumber(k).text().trimmed();
        all = all && (t.isEmpty() || t.startsWith('#'));
    }
    c.beginEditBlock();
    for (int k = first; k <= last; ++k) {
        QTextCursor l(document()->findBlockByNumber(k));
        const QString t = l.block().text();
        if (t.trimmed().isEmpty()) continue;
        if (!all) {
            l.insertText("# ");
            continue;
        }
        const int at = static_cast<int>(t.indexOf('#'));
        l.setPosition(l.block().position() + at);
        l.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, t.mid(at, 2) == "# " ? 2 : 1);
        l.removeSelectedText();
    }
    c.endEditBlock();
}

void Editor::keyPressEvent(QKeyEvent* e) {
    const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
    if (enter && (e->modifiers() & Qt::ControlModifier)) return emit runRequested();
    if (e->key() == Qt::Key_Slash && (e->modifiers() & Qt::ControlModifier)) return toggleComment();
    if (isReadOnly()) return QPlainTextEdit::keyPressEvent(e);
    if (e->key() == Qt::Key_Backtab) return shiftLines(false);
    if (e->key() == Qt::Key_Tab) {
        if (textCursor().hasSelection()) return shiftLines(true);
        return insertPlainText(QString(4 - textCursor().positionInBlock() % 4, ' '));
    }
    if (enter && !(e->modifiers() & (Qt::AltModifier | Qt::MetaModifier))) {
        // as the line above, and further in after a colon
        const QString before = textCursor().block().text().left(textCursor().positionInBlock());
        qsizetype n = 0;
        while (n < before.size() && (before[n] == ' ' || before[n] == '\t')) ++n;
        QString space = before.left(n);
        if (before.trimmed().endsWith(':')) space += "    ";
        insertPlainText("\n" + space);
        return ensureCursorVisible();
    }
    if (e->key() == Qt::Key_Backspace && !e->modifiers() && !textCursor().hasSelection()) {
        const QString before = textCursor().block().text().left(textCursor().positionInBlock());
        if (!before.isEmpty() && before.trimmed().isEmpty() && before.size() % 4 == 0 && !before.contains('\t')) {
            QTextCursor c = textCursor();
            c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, 4);
            return c.removeSelectedText();
        }
    }
    QPlainTextEdit::keyPressEvent(e);
}

}  // namespace script

// =================================================================== window

ScriptWindow::ScriptWindow(MainWindow* mw, quint64 id) : mw_(mw), id_(id) {
    editor_ = new script::Editor;
    if (const ScriptSpec* s = mw->project()->script(id)) editor_->setPlainText(s->text);
    editor_->document()->clearUndoRedoStacks();
    output_ = new QPlainTextEdit;
    output_->setReadOnly(true);
    output_->setFont(script::mono());
    output_->setMaximumBlockCount(5000);
    output_->setPlaceholderText(tx("Qui compare ciò che lo script stampa con print."));
    runner_ = new script::Runner(mw, this);

    auto button = [](const QString& text, const QString& tip) {
        auto* b = new QToolButton;
        b->setText(text);
        b->setToolTip(tip);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        return b;
    };
    run_ = button(QString::fromUtf8("▶ ") + tx("Esegui"), tx("Esegue lo script (Ctrl+Invio; Cmd+Invio su Mac)"));
    stop_ = button(QString::fromUtf8("■ ") + tx("Interrompi"), tx("Ferma lo script: ciò che ha già fatto nel progetto resta"));
    stop_->setEnabled(false);
    auto* clear = button(tx("Pulisci"), tx("Cancella ciò che è stato stampato"));
    state_ = new QLabel;
    auto* row = new QHBoxLayout;
    row->setContentsMargins(6, 4, 6, 2);
    row->addWidget(run_);
    row->addWidget(stop_);
    row->addWidget(clear);
    row->addSpacing(8);
    row->addWidget(state_, 1);
    auto* parts = new QSplitter(Qt::Vertical);
    parts->addWidget(editor_);
    parts->addWidget(output_);
    parts->setStretchFactor(0, 3);
    parts->setStretchFactor(1, 1);
    parts->setSizes({360, 130});
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addLayout(row);
    lay->addWidget(parts, 1);
    setFocusProxy(editor_);

    connect(run_, &QToolButton::clicked, this, &ScriptWindow::run);
    connect(stop_, &QToolButton::clicked, this, &ScriptWindow::stop);
    connect(clear, &QToolButton::clicked, output_, &QPlainTextEdit::clear);
    connect(editor_, &script::Editor::runRequested, this, &ScriptWindow::run);
    connect(editor_, &QPlainTextEdit::textChanged, this, [this] {
        ScriptSpec* s = mw_->project()->script(id_);
        if (!s || s->text == editor_->toPlainText()) return;
        s->text = editor_->toPlainText();
        mw_->project()->setModified();
    });
    flush_.setSingleShot(true);
    flush_.setInterval(40);
    connect(&flush_, &QTimer::timeout, this, &ScriptWindow::flush);
    connect(runner_, &script::Runner::printed, this, &ScriptWindow::show);
    connect(runner_, &script::Runner::failedAt, this, [this](int line) { editor_->markError(line); });
    connect(runner_, &script::Runner::finished, this, [this](int code, bool stopped, double seconds) {
        flush();
        run_->setEnabled(true);
        stop_->setEnabled(false);
        const QString time = QLocale().toString(seconds, 'f', seconds < 10 ? 1 : 0) + " s";
        state_->setText(stopped ? tx("Interrotto") : code ? QString(tx("Finito con un errore, %1")).arg(time) : QString(tx("Finito, %1")).arg(time));
    });
}

ScriptWindow::~ScriptWindow() { runner_->disconnect(this); }

void ScriptWindow::stop() { runner_->stop(); }

void ScriptWindow::run() {
    if (runner_->running()) return;
    ScriptSpec* s = mw_->project()->script(id_);
    if (!s) return;
    if (!s->trusted && !script::known(s->text)) {
        QMessageBox box(QMessageBox::Warning, tx("Script"),
                        QString(tx("Lo script «%1» è arrivato con questo file di progetto.\n\nUno script può leggere, cambiare e cancellare i file del computer: eseguilo solo se sai che cosa fa o se ti fidi di chi te l'ha dato.")).arg(s->name),
                        QMessageBox::NoButton, this);
        auto* go = box.addButton(tx("Esegui"), QMessageBox::AcceptRole);
        box.setDefaultButton(box.addButton(QMessageBox::Cancel));
        box.exec();
        if (box.clickedButton() != go) return;
    }
    const script::Python python = script::current();
    if (!python.ok) {
        QMessageBox::information(this, tx("Script"), tx("Non trovo Python 3.8 o successivo. Installalo da python.org, oppure indica dov'è con Script › Python da usare…"));
        return;
    }
    s = mw_->project()->script(id_);
    if (!s) return;
    s->trusted = true;
    script::remember(s->text);
    waiting_.clear();
    output_->clear();
    editor_->markError(0);
    QString err;
    if (!runner_->start(python, s->name + (s->name.endsWith(".py") ? "" : ".py"), s->text, &err)) {
        show(err + "\n", true);
        return;
    }
    run_->setEnabled(false);
    stop_->setEnabled(true);
    state_->setText(tx("In esecuzione…"));
}

void ScriptWindow::show(const QString& text, bool error) {
    if (text.isEmpty()) return;
    if (!waiting_.isEmpty() && waiting_.last().second == error) {
        QString& last = waiting_.last().first;
        last += text;
        if (last.size() > 4000000) last = last.right(1000000);  // a loop that never stops printing
    } else waiting_.append({text, error});
    if (waiting_.size() > 2000) flush();
    if (!flush_.isActive()) flush_.start();
}

void ScriptWindow::flush() {
    if (waiting_.isEmpty()) return;
    QTextCursor c(output_->document());
    for (const auto& [text, error] : waiting_) {
        c.movePosition(QTextCursor::End);
        QTextCharFormat f;
        if (error) f.setForeground(theme::tint(QColor(180, 0, 0)));
        c.insertText(text, f);
    }
    waiting_.clear();
    output_->moveCursor(QTextCursor::End);
    output_->moveCursor(QTextCursor::StartOfLine);
}

void ScriptWindow::saveAs() {
    const ScriptSpec* s = mw_->project()->script(id_);
    if (!s) return;
    QSettings st;
    QString path = QFileDialog::getSaveFileName(this, tx("Salva lo script"), st.value("script/folder", QDir::homePath()).toString() + "/" + s->name + (s->name.endsWith(".py") ? "" : ".py"),
                                                tx("Script Python (*.py)"));
    if (path.isEmpty()) return;
    st.setValue("script/folder", QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(s->text.toUtf8()) < 0 || !f.commit()) QMessageBox::warning(this, tx("Script"), tx("Impossibile scrivere ") + path);
}

// ===================================================================== menu

namespace script {
namespace {

void openScript(MainWindow& mw, const QString& name, const QString& text) {
    ScriptWindow* w = mw.openScript(mw.project()->addScript(name, text)->id);
    w->setFocus();
}

void openFile(MainWindow& mw) {
    QSettings st;
    const QString path = QFileDialog::getOpenFileName(&mw, tx("Apri uno script"), st.value("script/folder", QDir::homePath()).toString(), tx("Script Python (*.py);;Tutti i file (*)"));
    if (path.isEmpty()) return;
    st.setValue("script/folder", QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(&mw, tx("Script"), tx("Impossibile aprire ") + path);
        return;
    }
    QString text = QString::fromUtf8(f.readAll());
    openScript(mw, QFileInfo(path).completeBaseName(), text.remove('\r').remove(QChar(0xFEFF)));
}

void choosePython(MainWindow& mw) {
    QDialog d(&mw);
    d.setWindowTitle(tx("Python da usare"));
    auto* list = new QComboBox;
    auto* about = new QLabel;
    about->setWordWrap(true);
    QVector<Python> all;
    auto fill = [&](const QString& select) {
        list->clear();
        list->addItem(tx("Scelto dal programma"), QString());
        for (const Python& p : all)
            if (p.ok) list->addItem(QString("Python %1 — %2").arg(p.version, QDir::toNativeSeparators(p.path)), p.path);
        list->setCurrentIndex(std::max(0, list->findData(select)));
    };
    auto tell = [&] {
        const QString path = list->currentData().toString();
        Python p;
        for (const Python& x : all)
            if (x.ok && (x.path == path || (path.isEmpty() && (!p.ok || (!p.modules.contains("numpy") && x.modules.contains("numpy")))))) p = x;
        about->setText(!p.ok ? tx("Non trovo Python 3.8 o successivo. Si scarica da python.org; poi riapri questa finestra.")
                             : (path.isEmpty() ? QString("Python %1 — %2<br>").arg(p.version, QDir::toNativeSeparators(p.path).toHtmlEscaped()) : QString()) +
                                   (p.modules.isEmpty() ? tx("Non ha moduli scientifici: gli script funzionano lo stesso, con liste al posto degli array.") : QString(tx("Moduli scientifici: %1.")).arg(p.modules)));
    };
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList paths = candidates();
    const QString now = QSettings().value("script/python").toString();
    if (!now.isEmpty() && !paths.contains(now)) paths << now;
    all = examine(paths);
    QApplication::restoreOverrideCursor();
    fill(now);
    tell();
    QObject::connect(list, &QComboBox::currentIndexChanged, &d, tell);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* other = bb->addButton(tx("Altro…"), QDialogButtonBox::ActionRole);
    QObject::connect(other, &QPushButton::clicked, &d, [&] {
        const QString path = QFileDialog::getOpenFileName(&d, tx("Programma Python"), QDir::homePath());
        if (path.isEmpty()) return;
        const Python p = examine({path}).first();
        if (!p.ok) {
            QMessageBox::warning(&d, d.windowTitle(), tx("Non è un Python 3.8 o successivo:\n") + QDir::toNativeSeparators(path));
            return;
        }
        all << p;
        fill(path);
        tell();
    });
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto* lay = new QVBoxLayout(&d);
    lay->addWidget(list);
    lay->addWidget(about);
    lay->addWidget(bb);
    d.resize(560, d.sizeHint().height());
    if (d.exec() == QDialog::Accepted) choose(list->currentData().toString());
}

void help(MainWindow& mw) {
    auto* d = new QDialog(&mw);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tx("Il modulo singularity"));
    auto* text = new QTextBrowser;
    text->setHtml(theme::html(reference()));
    auto* lay = new QVBoxLayout(d);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(text);
    d->resize(820, 640);
    d->show();
}

}  // namespace

QString example(int which) {
    QStringList l;
    auto say = [&l](const QString& comment) { l << "# " + comment; };
    if (which == 0) {
        say(tx("sg è il progetto aperto: fogli, grafici, analisi."));
        l << "import singularity as sg" << "";
        l << "for sheet in sg.sheets():" << "    print(sheet.name, len(sheet))" << "";
    } else if (which == 1) {
        say(tx("Un foglio calcolato, il suo grafico e un fit."));
        l << "import math" << "import random" << "import singularity as sg" << "";
        l << "random.seed(1)" << "t = [i * 0.5 for i in range(60)]" << "v = [0.2 + 1.5 * math.exp(-x / 6) + random.gauss(0, 0.02) for x in t]" << "";
        say(tx("fra parentesi quadre l'unità"));
        l << QString("s = sg.new_sheet(\"%1\", {\"%2 [s]\": t, \"%3 [V]\": v})").arg(tx("Decadimento"), tx("Tempo"), tx("Potenziale"));
        l << "" << QString("f = sg.fit(s, \"%1\", \"y0 + A*exp(-x/tau)\", y0=0, A=1, tau=5)").arg(tx("Potenziale")) << "print(f)" << "";
        say(tx("una formula di Singularity: si ricalcola da sola se cambiano i dati"));
        l << QString("s.formula(\"%1 [V]\", \"({y0:.6g} + {A:.6g}*exp(-A/{tau:.6g}[s]))*1[V]\".format(**f))").arg(tx("Modello"));
        l << "" << QString("g = sg.plot(s, \"%1\", style=\"points\")").arg(tx("Potenziale")) << QString("g.add(s, \"%1\", color=\"#d62728\")").arg(tx("Modello"));
    } else if (which == 2) {
        say(tx("La stessa cosa su tutti i fogli: una riga di risultati per ogni colonna."));
        l << "import math" << "import singularity as sg" << "";
        l << "names, points, means, highest = [], [], [], []" << "for s in sg.sheets():" << "    for c in s.columns:" << "        if c[\"text\"]:" << "            continue";
        l << "        " "values = [x for x in s[c[\"short\"]] if not math.isnan(x)]" << "        if not values:" << "            continue";
        l << "        names.append(s.name + \" · \" + (c[\"name\"] or c[\"short\"]))" << "        points.append(len(values))" << "        means.append(sum(values) / len(values))" << "        highest.append(max(values))" << "";
        l << QString("sg.new_sheet(\"%1\", {\"%2\": names, \"n\": points, \"%3\": means, \"%4\": highest})").arg(tx("Riassunto"), tx("Colonna"), tx("Media"), tx("Massimo"));
        l << "print(len(names))";
    } else {
        say(tx("Tutti i file CSV di una cartella: un foglio e un grafico per ognuno."));
        l << "from pathlib import Path" << "import singularity as sg" << "";
        say(tx("la cartella del progetto; cambiala con la tua"));
        l << "folder = Path(\".\")" << "" << "for path in sorted(folder.glob(\"*.csv\")):" << "    s = sg.import_file(path)" << "    columns = [c[\"short\"] for c in s.columns if not c[\"text\"]]";
        l << "    if len(columns) > 1:" << "        g = sg.plot(s, *columns[1:], name=path.stem, title=path.stem)";
        l << "        " + QString("# %1").arg(tx("togli il commento per avere anche le immagini")) << "        # g.save(folder / (path.stem + \".png\"))" << "    print(path.name, len(s))";
    }
    return l.join("\n") + "\n";
}

QString reference() {
    QString h = "<style>td{padding:3px 12px 3px 0} code{white-space:pre}</style><div style='margin:14px'><h2>singularity</h2><p>" +
                tx("Il modulo è già pronto negli script: basta <code>import singularity as sg</code>. Le colonne si indicano con il nome breve (A, B…) o con quello lungo, e arrivano come array di numpy, oppure come liste se numpy non c'è. Una cella vuota è NaN.") + "</p>";
    auto part = [&h](const QString& title) { h += "<h3>" + title + "</h3><table>"; };
    auto row = [&h](const char* code, const QString& what) { h += "<tr><td><code>" + QString::fromUtf8(code).toHtmlEscaped() + "</code></td><td>" + what + "</td></tr>"; };
    part(tx("Fogli"));
    row("sg.sheets()", tx("tutti i fogli"));
    row("s = sg.sheet(\"nome\")", tx("un foglio; senza nome, l'ultimo usato"));
    row("s[\"A\"]", tx("legge una colonna"));
    row("s[\"Potenza [mW]\"] = p", tx("scrive una colonna: quella, se c'è già, altrimenti una nuova"));
    row("s.set(nome, valori, unit=, comment=, role=)", tx("lo stesso, con unità, commento e ruolo (x, y, z, xerr, yerr, label)"));
    row("s.formula(\"Q [mAh]\", \"A*B\")", tx("una formula di Singularity, che segue le altre colonne"));
    row("s.columns, len(s), s.unit(\"A\")", tx("le colonne con nomi e unità, il numero di righe, un'unità"));
    row("s.to_dict(), s.to_pandas()", tx("tutto il foglio"));
    row("s.delete(\"A\", …), s.save(\"dati.csv\")", tx("elimina colonne; esporta in .txt o .csv"));
    row("sg.new_sheet(\"nome\", {\"t [s]\": t, \"V [V]\": v})", tx("un foglio nuovo, da un dizionario o da un DataFrame"));
    row("sg.import_file(\"dati.csv\")", tx("importa un file di testo o Excel"));
    h += "</table>";
    part(tx("Grafici"));
    row("g = sg.plot(s, \"B\", \"C\", x=\"A\", style=\"line\")", tx("un grafico; stili: line, points, both, columns"));
    row("g.add(s, \"D\", right=True, yerr=, color=, label=)", tx("aggiunge curve, anche sull'asse destro o con le barre d'errore"));
    row("g.set(title=, xlabel=, ylabel=, xlog=, xlim=(a, b), …)", tx("l'aspetto; anche ylog, ylim, legend, grid, size (single o double)"));
    row("g.save(\"figura.pdf\", dpi=300)", tx("esporta in .png, .jpg, .svg o .pdf"));
    row("sg.graphs(), sg.graph(\"nome\")", tx("i grafici del progetto"));
    h += "</table>";
    part(tx("Altro"));
    row("f = sg.fit(s, \"B\", \"a*exp(-x/t)\", a=1, t=10)", tx("un fit: f[\"a\"], f.errors[\"a\"], f.r2; anche linear, polynomial o un modello pronto"));
    row("sg.constants(), sg.set_constant(\"area\", 0.5, \"cm^2\")", tx("le costanti del progetto"));
    row("sg.note(titolo, testo), sg.log(titolo, testo)", tx("scrive una nota, o nel riquadro Risultati"));
    row("sg.project()", tx("tutto ciò che c'è nel progetto, come dizionario"));
    row("sg.call(\"strumento\", argomento=…)", tx("uno qualunque degli strumenti qui sotto, con i suoi argomenti"));
    h += "</table>";
    h += "<p>" + tx("Gli errori sono eccezioni <code>sg.SingularityError</code>. I percorsi dei file partono dalla cartella del progetto. Ogni modifica a un foglio si annulla come se l'avessi fatta tu.") + "</p>";
    h += "<h3>" + tx("Strumenti per sg.call") + "</h3><p>" + tx("Sono gli stessi del server MCP, con nomi e descrizioni in italiano.") + "</p><table>";
    for (const mcp::Tool& t : mcp::tools()) {
        const QJsonObject schema = QJsonDocument::fromJson(t.schema).object();
        const QJsonArray needed = schema["required"].toArray();
        QStringList args;
        const QJsonObject props = schema["properties"].toObject();
        for (const auto& k : needed) args << "<b>" + k.toString() + "</b>";
        for (auto it = props.begin(); it != props.end(); ++it)
            if (!needed.contains(it.key())) args << it.key();
        h += QString("<tr><td><code>%1</code></td><td>%2<br><span style='color:gray'>%3</span></td></tr>").arg(QString::fromUtf8(t.name), QString::fromUtf8(t.description).toHtmlEscaped(), args.join(", "));
    }
    return h + "</table></div>";
}

QIcon icon() {
    QPixmap p(64, 64);
    p.fill(Qt::transparent);
    QPainter d(&p);
    d.setRenderHint(QPainter::Antialiasing);
    d.setPen(Qt::NoPen);
    d.setBrush(QColor(60, 160, 90));  // seen on a light ground and on a dark one
    d.drawPolygon(QPolygonF{{14, 8}, {56, 32}, {14, 56}});
    d.end();
    return QIcon(p);
}

void buildMenu(MainWindow& mw, QMenu* menu) {
    menu->addAction(tx("Nuovo script"), &mw, [&mw] { openScript(mw, {}, example(0)); });
    menu->addAction(tx("Apri un file .py…"), &mw, [&mw] { openFile(mw); });
    menu->addAction(tx("Salva come file .py…"), &mw, [&mw] {
        if (auto* w = mw.activeScriptWindow()) w->saveAs();
        else mw.status(tx("Porta in primo piano uno script."));
    });
    QMenu* ex = menu->addMenu(tx("Esempi"));
    const QString names[] = {tx("Dati, fit e grafico"), tx("Riassunto di tutti i fogli"), tx("Tutti i file di una cartella")};
    for (int k = 0; k < 3; ++k) ex->addAction(names[k], &mw, [&mw, k, name = names[k]] { openScript(mw, name, example(k + 1)); });
    menu->addSeparator();
    menu->addAction(tx("Esegui"), QKeySequence(Qt::CTRL | Qt::Key_R), &mw, [&mw] {
        if (auto* w = mw.activeScriptWindow()) w->run();
        else mw.status(tx("Porta in primo piano uno script."));
    });
    menu->addAction(tx("Interrompi"), &mw, [&mw] {
        if (auto* w = mw.activeScriptWindow()) w->stop();
    });
    menu->addSeparator();
    menu->addAction(tx("Python da usare…"), &mw, [&mw] { choosePython(mw); })->setMenuRole(QAction::NoRole);
    menu->addAction(tx("Il modulo singularity"), &mw, [&mw] { help(mw); });
}

}  // namespace script
