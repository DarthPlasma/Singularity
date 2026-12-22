#include "app/Calculator.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QVBoxLayout>
#include <cmath>

#include "app/Lang.h"
#include "app/Project.h"
#include "app/Settings.h"

namespace {

class Context : public sing::EvalContext {
public:
    Context(const sing::ConstantTable& t, const sing::Value& ans) : table_(t), ans_(ans) {}
    size_t rows() const override { return 1; }
    bool variable(const std::string& n, sing::Value& out) override {
        if (n != "ans") return false;
        out = ans_;
        return true;
    }
    bool constant(const std::string& n, sing::Value& out) override {
        for (const sing::UserConstant& k : table_)
            if (k.name == n) {
                if (!k.error.empty()) throw sing::EvalError("$" + n + ": " + k.error);
                out = sing::Value::number(k.value, k.unit.empty() ? sing::Unit{} : sing::parseUnit(k.unit).unit);
                if (sing::markOf(k.value) == sing::Mark::Complex) out.cx = {k.z};
                return true;
            }
        return false;
    }

private:
    const sing::ConstantTable& table_;
    sing::Value ans_;
};

QString number(double v) {
    if (std::isinf(v)) return v > 0 ? "∞" : "−∞";
    return prefs::inSheet(QString::number(v, 'g', 12));
}

}  // namespace

Calculator::Calculator(Project* p, QWidget* parent) : QDialog(parent), project_(p) {
    setWindowTitle(tx("Calcolatrice scientifica"));
    line_ = new QLineEdit;
    QFont big = font();
    big.setPointSizeF(big.pointSizeF() * 1.35);
    line_->setFont(big);
    line_->setPlaceholderText(tx("per esempio: 2*sin(30) oppure 5[mV]/2[mA]"));
    result_ = new QLabel;
    big.setPointSizeF(big.pointSizeF() * 1.3);
    result_->setFont(big);
    result_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    result_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    result_->setMinimumHeight(QFontMetrics(big).height() + 8);
    result_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    history_ = new QListWidget;
    history_->setMinimumWidth(220);
    history_->setToolTip(tx("Doppio clic: riprende il calcolo"));
    memoryMark_ = new QLabel(" ");

    degrees_ = QSettings().value("calculator/degrees", false).toBool();
    angle_ = new QPushButton(degrees_ ? "DEG" : "RAD");
    angle_->setToolTip(tx("Angoli in radianti (RAD) o in gradi (DEG)"));
    auto* top = new QHBoxLayout;
    top->addWidget(angle_);
    for (const char* k : {"MC", "MR", "M+", "M−"}) {
        auto* b = new QPushButton(k);
        connect(b, &QPushButton::clicked, this, [this, k] { press(k); });
        top->addWidget(b);
    }
    top->addWidget(memoryMark_, 1);

    auto* grid = new QGridLayout;
    grid->setSpacing(4);
    const char* const keys[5][9] = {{"sin", "cos", "tan", "x²", "7", "8", "9", "⌫", "C"},
                                    {"asin", "acos", "atan", "xʸ", "4", "5", "6", "×", "÷"},
                                    {"ln", "log", "exp", "√", "1", "2", "3", "+", "−"},
                                    {"sinh", "cosh", "tanh", "1/x", "0", ".", "EE", "(", ")"},
                                    {"n!", "|x|", "10ˣ", "[ ]", "pi", "e", "ans", "=", nullptr}};
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 9; ++c) {
            if (!keys[r][c]) continue;
            const QString k = QString::fromUtf8(keys[r][c]);
            auto* b = new QPushButton(k);
            b->setAutoDefault(false);
            b->setFocusPolicy(Qt::NoFocus);
            b->setMinimumWidth(46);
            if (k == "[ ]") b->setToolTip(tx("Unità di misura, per esempio 5[mV]"));
            if (k == "EE") b->setToolTip(tx("Potenza di dieci, per esempio 1.5e-3"));
            if (k == "=") {
                b->setDefault(true);
                grid->addWidget(b, r, c, 1, 2);
            } else {
                grid->addWidget(b, r, c);
            }
            connect(b, &QPushButton::clicked, this, [this, k] { press(k); });
        }
    for (QPushButton* b : findChildren<QPushButton*>()) b->setAutoDefault(false);
    angle_->setAutoDefault(false);

    auto* left = new QVBoxLayout;
    left->addWidget(line_);
    left->addWidget(result_);
    left->addLayout(top);
    left->addLayout(grid);
    auto* lay = new QHBoxLayout(this);
    lay->addLayout(left, 3);
    lay->addWidget(history_, 1);

    connect(angle_, &QPushButton::clicked, this, [this] { press("RAD"); });
    connect(line_, &QLineEdit::textChanged, this, [this] { live(); });
    connect(line_, &QLineEdit::textEdited, this, [this](const QString& t) {
        // typed on the keyboard after a result: an operator goes on from it
        if (fresh_ && t.size() == 1 && QString("+-*/^").contains(t[0])) line_->setText("ans" + t);
        fresh_ = false;
    });
    connect(line_, &QLineEdit::returnPressed, this, &Calculator::equals);
    connect(history_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        line_->setText(it->data(Qt::UserRole).toString());
        fresh_ = false;
        line_->setFocus();
    });
    line_->setFocus();
}

QString Calculator::line() const { return line_->text(); }
QString Calculator::shown() const { return result_->text(); }

bool Calculator::evaluate(const QString& text, sing::Value& v, QString& err) {
    QString t = text.trimmed();
    // a comma out of any bracket cannot divide arguments: 1,5 is 1.5
    int depth = 0;
    for (QChar& c : t) {
        depth += (c == '(') - (c == ')');
        if (c == ',' && depth == 0) c = '.';
    }
    if (degrees_) {
        // the functions in degrees of the sheets
        static const QRegularExpression f("(?<![A-Za-z0-9_$])(a?(?:sin|cos|tan))\\s*\\(");
        t.replace(f, "\\1d(");
    }
    sing::Expression e;
    std::string msg;
    if (!e.parse(ss(t), msg)) {
        err = qs(msg);
        return false;
    }
    try {
        Context c(project_->constants(), ans_);
        v = e.evaluate(c);
    } catch (const std::exception& x) {
        err = qs(x.what());
        return false;
    }
    if (!v.scalar && v.v.size() != 1) {
        err = tx("Il risultato non è un numero solo.");
        return false;
    }
    v.scalar = true;
    const sing::Mark m = sing::markOf(v.at(0));
    if (m == sing::Mark::DivZero) err = tx("Divisione per zero");
    else if (m == sing::Mark::Complex) return true;
    else if (std::isnan(v.at(0))) err = tx("Il risultato non è un numero");
    return err.isEmpty();
}

QString Calculator::result(const QString& text, bool* ok) {
    QString err;
    sing::Value v;
    const bool good = evaluate(text, v, err);
    if (ok) *ok = good;
    if (!good) return err;
    last_ = v;
    QString out;
    if (sing::markOf(v.at(0)) == sing::Mark::Complex) {
        const sing::CQuad z = v.cat(0);
        const double re = z.re.hi, im = z.im.hi;
        out = (re == 0 ? QString() : number(re) + (im < 0 ? " − " : " + ")) + (re == 0 && im < 0 ? "−" : "") +
              (std::fabs(im) == 1 ? QString() : number(std::fabs(im))) + "i";
    } else {
        out = number(v.at(0));
    }
    const QString u = qs(v.unit.pretty());
    return u.isEmpty() ? out : out + " " + u;
}

void Calculator::live() {
    if (line_->text().trimmed().isEmpty()) {
        result_->clear();
        return;
    }
    bool ok = false;
    const QString r = result(line_->text(), &ok);
    result_->setStyleSheet(ok ? "" : "color:#888;");
    result_->setText(ok ? "= " + r : "…");
    result_->setToolTip(ok ? QString() : r);
}

void Calculator::equals() {
    const QString t = line_->text().trimmed();
    if (t.isEmpty()) return;
    bool ok = false;
    const QString r = result(t, &ok);
    result_->setStyleSheet(ok ? "" : "color:#c62828;");
    if (!ok) {
        result_->setText(r);
        return;
    }
    ans_ = last_;
    result_->setText("= " + r);
    auto* it = new QListWidgetItem(t + "\n    = " + r);
    it->setData(Qt::UserRole, t);
    history_->addItem(it);
    history_->scrollToBottom();
    fresh_ = true;
    line_->selectAll();
}

void Calculator::insert(const QString& t, int back) {
    if (fresh_) {
        const bool goesOn = QString("+-*/^").contains(t[0]);
        line_->setText(goesOn ? "ans" : "");
        fresh_ = false;
    }
    line_->insert(t);
    line_->setCursorPosition(line_->cursorPosition() - back);
    line_->setFocus();
}

void Calculator::press(const QString& k) {
    auto function = [this](const QString& f) {
        // around what is selected, or around the result just found
        const QString sel = fresh_ ? "ans" : line_->selectedText();
        if (fresh_) line_->clear();
        fresh_ = false;
        line_->insert(f + "(" + sel + (sel.isEmpty() ? "" : ")"));
        line_->setFocus();
    };
    static const QMap<QString, QString> functions = {{"n!", "fact"}, {"|x|", "abs"}, {"√", "sqrt"}, {"10ˣ", "exp10"}};
    static const QMap<QString, QString> plain = {{"×", "*"}, {"÷", "/"}, {"−", "-"}, {"x²", "^2"}, {"xʸ", "^"}, {"1/x", "^(-1)"}, {"EE", "e"}};
    if (k == "=") equals();
    else if (k == "C") {
        line_->clear();
        result_->clear();
        fresh_ = false;
        line_->setFocus();
    } else if (k == "⌫") {
        fresh_ = false;
        line_->hasSelectedText() ? line_->deselect() : void();
        line_->backspace();
        line_->setFocus();
    } else if (k == "RAD" || k == "DEG") {
        degrees_ = !degrees_;
        angle_->setText(degrees_ ? "DEG" : "RAD");
        QSettings().setValue("calculator/degrees", degrees_);
        live();
    } else if (k == "MC") {
        memory_ = sing::Value::number(0);
        memoryMark_->setText(" ");
    } else if (k == "MR") {
        // as a number with its unit, to be read in the line
        const QString u = qs(memory_.unit.symbol());
        if (sing::markOf(memory_.at(0)) != sing::Mark::Complex) insert(QString::number(memory_.at(0), 'g', 15) + (u.isEmpty() ? "" : "[" + u + "]"));
    } else if (k == "M+" || k == "M−") {
        bool ok = false;
        result(line_->text(), &ok);
        if (!ok) return;
        const sing::Value add = last_;
        if (memory_.at(0) == 0) memory_ = sing::Value::number(0, add.unit);
        if (!memory_.unit.compatible(add.unit) || sing::markOf(add.at(0)) == sing::Mark::Complex) {
            result_->setStyleSheet("color:#c62828;");
            result_->setText(tx("In memoria c'è un'altra grandezza"));
            return;
        }
        const double v = sing::convertValue(add.at(0), add.unit, memory_.unit);
        memory_ = sing::Value::number(memory_.at(0) + (k == "M+" ? v : -v), memory_.unit);
        const QString u = qs(memory_.unit.pretty());
        memoryMark_->setText("M = " + number(memory_.at(0)) + (u.isEmpty() ? "" : " " + u));
    } else if (k == "[ ]") insert("[]", 1);
    else if (functions.contains(k)) function(functions[k]);
    else if (plain.contains(k)) insert(plain[k]);
    else if (k.size() > 1 && sing::isFunctionName(ss(k))) function(k);
    else insert(k);
}
