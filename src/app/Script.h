// Python scripts of the project. They run in the Python of the user, another
// process: the module `singularity` (resources/python) sends its requests to
// this window through the pipes of that process, and they are the tools of
// McpTools.cpp. Nothing runs unless the user starts it.
#pragma once

#include <QPlainTextEdit>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QIcon>
#include <QPointer>
#include <QProcess>
#include <QSyntaxHighlighter>
#include <QTemporaryDir>
#include <QTimer>
#include <QWidget>
#include <memory>
#include <optional>

class MainWindow;
class QLabel;
class QMenu;
class QToolButton;

namespace script {

struct Python {
    QString path, version, modules;  // modules: those of science that it has
    bool ok = false;                 // it answers, and is recent enough
};
QStringList candidates();                          // where one usually is
QVector<Python> examine(const QStringList& paths);  // asks all of them together
Python current();                                   // the chosen one, or the best found; not ok: none
void choose(const QString& path);                   // empty: by itself

// Scripts that came with a file and that the user has already accepted.
void setRemember(bool on);  // a real session only
void remember(const QString& text);
bool known(const QString& text);

class Runner : public QObject {
    Q_OBJECT
public:
    Runner(MainWindow* mw, QObject* parent);
    ~Runner() override;
    bool start(const Python& python, const QString& name, const QString& text, QString* err);
    void stop();
    bool running() const { return process_ != nullptr; }

signals:
    void printed(const QString& text, bool error);
    void failedAt(int line);
    void finished(int code, bool stopped, double seconds);

private:
    MainWindow* mw_;
    QProcess* process_ = nullptr;
    std::unique_ptr<QTemporaryDir> folder_;
    QByteArray got_;
    std::optional<QJsonObject> asked_;  // the call that waits: the script is still until it has its answer
    QTimer retry_;
    QElapsedTimer clock_;
    bool stopped_ = false;

    void read();
    void serve();
    void ended(int code, bool crashed);
    QJsonObject own(const QString& name, const QJsonObject& args, bool& mine);
};

class Highlighter : public QSyntaxHighlighter {
public:
    explicit Highlighter(QTextDocument* d);

protected:
    void highlightBlock(const QString& text) override;
};

// Python source: numbers of the lines, colours, indentation.
class Editor : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit Editor(QWidget* parent = nullptr);
    void markError(int line);  // 0: none
    void paintNumbers(QPaintEvent* e);
    int numbersWidth() const;

signals:
    void runRequested();

protected:
    void resizeEvent(QResizeEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    QWidget* numbers_;
    Highlighter* colours_;
    int error_ = 0;
    void shiftLines(bool right);
    void toggleComment();
    void highlightLine();
};

}  // namespace script

class ScriptWindow : public QWidget {
    Q_OBJECT
public:
    ScriptWindow(MainWindow* mw, quint64 id);
    ~ScriptWindow() override;
    quint64 scriptId() const { return id_; }
    script::Editor* editor() const { return editor_; }
    QPlainTextEdit* output() const { return output_; }
    script::Runner* runner() const { return runner_; }
    void run();
    void stop();
    void saveAs();

private:
    MainWindow* mw_;
    quint64 id_;
    script::Editor* editor_;
    QPlainTextEdit* output_;
    script::Runner* runner_;
    QToolButton *run_, *stop_;
    QLabel* state_;
    QTimer flush_;
    QVector<QPair<QString, bool>> waiting_;  // printed, not shown yet
    void show(const QString& text, bool error);
    void flush();
};

namespace script {
QIcon icon();
void buildMenu(MainWindow& mw, QMenu* menu);
QString example(int which);  // 0: what a new script says
QString reference();         // the page of the help, HTML
}  // namespace script
