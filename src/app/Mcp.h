// MCP: an assistant (Claude) that reads and changes the project open in the
// window. The client starts this same program with --mcp: that process only
// passes each request to the window through a local socket of the user, so it
// works whichever of the two is started first. The server is off until it is
// switched on from its menu.
#pragma once

#include <QAction>
#include <QDialog>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QTimer>
#include <memory>

class MainWindow;
class QLabel;
class QLocalServer;
class QLocalSocket;
class QMenu;
class QPlainTextEdit;
class QComboBox;

namespace mcp {

// What a tool does, for the consents.
enum class Effect { Read, Change, Disk };
struct Tool {
    const char* name;
    Effect effect;
    const char* description;
    const char* schema;  // JSON, the properties of the arguments and the required ones
};
const QList<Tool>& tools();
const Tool* tool(const QString& name);
QString title(const QString& name);  // for the user: "Creare un foglio"

struct Reply {
    QString text;
    QImage image;
    bool error = false;
};
// Executes a tool on the project of the window.
Reply run(MainWindow& mw, const QString& name, const QJsonObject& args);
bool busy();  // one is being executed: for the assistant or for a script

int bridge(int argc, char** argv);  // the process started by the client
QString socketName();

// The configuration for Claude: the entry for this program added to what is
// there already. False: the file is there and cannot be understood.
QJsonObject configuration(const QJsonObject& before = {});
bool writeConfiguration(const QString& path, QString* err);

class ConsentDialog;

class Server : public QObject {
    Q_OBJECT
public:
    enum class Level { All, Disk, Step };  // asks: never, for writing files, for every change

    explicit Server(MainWindow* mw);
    ~Server() override;
    void buildMenu(QMenu* menu);
    void restore();  // as it was left: a real session only
    bool start(QString* err);
    void stop();
    bool running() const { return server_ != nullptr; }
    Level level() const { return level_; }
    void setLevel(Level l);
    ConsentDialog* asking() const { return dialog_; }

private:
    struct Request {
        QPointer<QLocalSocket> from;
        QString client, tool;
        QJsonObject args;
        qint64 since = 0;
    };
    MainWindow* mw_;
    QLocalServer* server_ = nullptr;
    Level level_ = Level::Step;
    QQueue<Request> queue_;
    QTimer retry_;          // while a box of the program is open
    bool busy_ = false;     // a tool is running
    bool keep_ = false;     // the choices are remembered
    QPointer<ConsentDialog> dialog_;
    QPointer<QAction> on_, state_;  // the menu goes before the server when the window closes
    QList<QAction*> levels_;

    void accept();
    void next();
    void execute(const Request& r);
    void answer(const Request& r, const Reply& a);
    void show(const QString& text);
    void setUp();
};

// The question for a change: not modal, the program can be used meanwhile.
class ConsentDialog : public QDialog {
    Q_OBJECT
public:
    // projectFile: where the project is saved if no path is given
    ConsentDialog(const QString& client, const QString& tool, QJsonObject args, const QString& projectFile, QWidget* parent);
signals:
    void answered(bool yes, bool always);
};

// The JSON file for Claude Code or Claude Desktop.
class SetupDialog : public QDialog {
    Q_OBJECT
public:
    explicit SetupDialog(QWidget* parent = nullptr);

private:
    QComboBox* which_;
    QLabel* help_;
    QPlainTextEdit* text_;
    void fill();
    void create();
};

}  // namespace mcp
