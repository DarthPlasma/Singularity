#include "app/Lang.h"
#include "app/Theme.h"
#include "app/CircuitEditor.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <functional>

#include "eis/circuit.h"

namespace {
constexpr double kLeafW = 74, kLeafH = 58, kLeafMid = 22, kSerGap = 18, kParPad = 22, kParVGap = 10, kLead = 30;

QString prefixOf(const QString& name) {
    const sing::eis::ElementType* t = sing::eis::elementTypeFor(name.toStdString());
    return t ? QString::fromStdString(t->prefix) : QString();
}

struct Size {
    double w, h, mid;
};

using Node = CircuitEditor::Node;

Size measure(const Node& n) {
    if (n.kind == Node::El) return {kLeafW, kLeafH, kLeafMid};
    std::vector<Size> ms;
    for (const auto& c : n.children) ms.push_back(measure(*c));
    if (n.kind == Node::Ser) {
        double mid = 0, w = 0;
        for (const Size& m : ms) mid = std::max(mid, m.mid);
        double h = 0;
        for (const Size& m : ms) {
            h = std::max(h, mid + (m.h - m.mid));
            w += m.w;
        }
        return {w + kSerGap * (ms.size() - 1), h, mid};
    }
    double inner = 0, h = 0;
    for (const Size& m : ms) {
        inner = std::max(inner, m.w);
        h += m.h;
    }
    return {inner + 2 * kParPad, h + kParVGap * (ms.size() - 1), ms[0].mid};
}

void symbol(QPainter& p, const QString& prefix, double x0, double y, double x1) {
    QPainterPath path;
    double cx = (x0 + x1) / 2;
    QString boxText;
    if (prefix == "R") {
        path.moveTo(x0, y);
        path.lineTo(cx - 18, y);
        path.addRect(cx - 18, y - 7, 36, 14);
        path.moveTo(cx + 18, y);
        path.lineTo(x1, y);
    } else if (prefix == "C") {
        path.moveTo(x0, y);
        path.lineTo(cx - 4, y);
        path.moveTo(cx - 4, y - 12);
        path.lineTo(cx - 4, y + 12);
        path.moveTo(cx + 4, y - 12);
        path.lineTo(cx + 4, y + 12);
        path.moveTo(cx + 4, y);
        path.lineTo(x1, y);
    } else if (prefix == "L") {
        path.moveTo(x0, y);
        path.lineTo(cx - 20, y);
        for (int i = 0; i < 4; ++i) path.arcTo(QRectF(cx - 20 + 10 * i, y - 6, 10, 12), 180, -180);
        path.lineTo(x1, y);
    } else if (prefix == "CPE" || prefix == "Q") {
        path.moveTo(x0, y);
        path.lineTo(cx - 3, y);
        for (double dx : {-3.0, 5.0}) {
            path.moveTo(cx + dx - 5, y - 12);
            path.lineTo(cx + dx, y);
            path.lineTo(cx + dx - 5, y + 12);
        }
        path.moveTo(cx + 5, y);
        path.lineTo(x1, y);
    } else {
        path.moveTo(x0, y);
        path.lineTo(cx - 16, y);
        path.addRect(cx - 16, y - 10, 32, 20);
        path.moveTo(cx + 16, y);
        path.lineTo(x1, y);
        boxText = prefix;
    }
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    if (!boxText.isEmpty()) {
        QFont f = p.font();
        f.setPixelSize(10);
        p.setFont(f);
        p.drawText(QRectF(cx - 16, y - 10, 32, 20), Qt::AlignCenter, boxText);
    }
}

std::unique_ptr<Node> fromCircuit(const sing::eis::Node& n) {
    auto out = std::make_unique<Node>();
    if (n.kind == sing::eis::Node::Element) {
        out->kind = Node::El;
        out->name = QString::fromStdString(n.name);
    } else {
        out->kind = n.kind == sing::eis::Node::Series ? Node::Ser : Node::Par;
        for (const auto& c : n.children) out->children.push_back(fromCircuit(*c));
    }
    return out;
}

// Draws n and its parts, telling each part its rectangle. subscripts: R₁, as
// in a paper, and not R1, as it is typed.
void place(QPainter& p, Node* n, double x, double y, const QFont& base, bool subscripts, std::vector<Node*>* nodes) {
    Size s = measure(*n);
    n->rect = QRectF(x, y, s.w, s.h);
    if (nodes) nodes->push_back(n);
    QPen pen(theme::page(QColor(30, 30, 30)), 1.6);
    p.setPen(pen);
    if (n->kind == Node::El) {
        symbol(p, prefixOf(n->name), x, y + s.mid, x + s.w);
        QFont f = base;
        f.setPixelSize(subscripts ? 15 : 12);
        p.setFont(f);
        qsizetype cut = n->name.size();
        while (subscripts && cut > 1 && n->name[cut - 1].isDigit()) --cut;
        if (cut == n->name.size()) {
            p.drawText(QRectF(x, y + s.mid + 13, s.w, 18), Qt::AlignHCenter | Qt::AlignTop, n->name);
            return;
        }
        QFont small = f;
        small.setPixelSize(11);
        const QString head = n->name.left(cut), tail = n->name.mid(cut);
        const double w1 = QFontMetricsF(f).horizontalAdvance(head), w2 = QFontMetricsF(small).horizontalAdvance(tail);
        const QPointF at(x + (s.w - w1 - w2) / 2, y + s.mid + 13 + QFontMetricsF(f).ascent());
        p.drawText(at, head);
        p.setFont(small);
        p.drawText(at + QPointF(w1, 4), tail);
        return;
    }
    if (n->kind == Node::Ser) {
        double cx = x;
        for (size_t i = 0; i < n->children.size(); ++i) {
            Node* c = n->children[i].get();
            Size cs = measure(*c);
            place(p, c, cx, y + s.mid - cs.mid, base, subscripts, nodes);
            cx += cs.w;
            if (i + 1 < n->children.size()) {
                p.setPen(pen);
                p.drawLine(QPointF(cx, y + s.mid), QPointF(cx + kSerGap, y + s.mid));
                cx += kSerGap;
            }
        }
        return;
    }
    double inner = s.w - 2 * kParPad, cy = y, lastMid = y + s.mid;
    for (auto& cp : n->children) {
        Node* c = cp.get();
        Size cs = measure(*c);
        double bx = x + kParPad + (inner - cs.w) / 2;
        place(p, c, bx, cy, base, subscripts, nodes);
        p.setPen(pen);
        p.drawLine(QPointF(x, cy + cs.mid), QPointF(bx, cy + cs.mid));
        p.drawLine(QPointF(bx + cs.w, cy + cs.mid), QPointF(x + s.w, cy + cs.mid));
        lastMid = cy + cs.mid;
        cy += cs.h + kParVGap;
    }
    p.drawLine(QPointF(x, y + s.mid), QPointF(x, lastMid));
    p.drawLine(QPointF(x + s.w, y + s.mid), QPointF(x + s.w, lastMid));
    p.setBrush(pen.color());
    for (double xx : {x, x + s.w}) {
        p.drawEllipse(QPointF(xx, y + s.mid), 2.5, 2.5);
        p.drawEllipse(QPointF(xx, lastMid), 2.5, 2.5);
    }
}

void walk(Node* n, const std::function<void(Node*)>& f) {
    if (!n) return;
    f(n);
    for (auto& c : n->children) walk(c.get(), f);
}
}  // namespace

QSizeF circuitSize(const QString& text) {
    try {
        const sing::eis::Circuit c(text.toStdString());
        const Size s = measure(*fromCircuit(c.root()));
        return {s.w + 2 * kLead + 12, s.h + 8};
    } catch (const std::exception&) {
        return {};
    }
}

void drawCircuit(QPainter& p, const QString& text, const QRectF& in, const QString& family) {
    const QSizeF size = circuitSize(text);
    if (!size.isValid() || in.isEmpty()) return;
    const sing::eis::Circuit c(text.toStdString());
    auto root = fromCircuit(c.root());
    const Size s = measure(*root);
    const double k = std::min(in.width() / size.width(), in.height() / size.height());
    p.save();
    p.translate(in.center() - QPointF(size.width(), size.height()) * k / 2);
    p.scale(k, k);
    p.translate(6, 6);
    QFont base = p.font();
    base.setBold(false);
    base.setItalic(false);
    if (!family.isEmpty()) base.setFamily(family);
    place(p, root.get(), kLead, 0, base, true, nullptr);
    p.setPen(QPen(theme::page(QColor(30, 30, 30)), 1.6));
    p.drawLine(QPointF(4, s.mid), QPointF(kLead, s.mid));
    p.drawLine(QPointF(kLead + s.w, s.mid), QPointF(2 * kLead + s.w - 4, s.mid));
    p.setBrush(theme::page(Qt::white));
    p.drawEllipse(QPointF(4, s.mid), 4, 4);
    p.drawEllipse(QPointF(2 * kLead + s.w - 4, s.mid), 4, 4);
    p.restore();
}

QString CircuitEditor::Node::toString() const {
    if (kind == El) return name;
    QStringList parts;
    for (const auto& c : children) parts << c->toString();
    if (kind == Ser) return parts.join("-");
    return "p(" + parts.join(",") + ")";
}

std::unique_ptr<CircuitEditor::Node> CircuitEditor::Node::clone() const {
    auto n = std::make_unique<Node>();
    n->kind = kind;
    n->name = name;
    for (const auto& c : children) n->children.push_back(c->clone());
    return n;
}

// ---------------------------------------------------------------- view

class CircuitEditor::View : public QWidget {
public:
    explicit View(CircuitEditor* ed) : QWidget(ed), ed_(ed) {
        setMinimumHeight(150);
        setFocusPolicy(Qt::ClickFocus);
    }
    std::vector<Node*> nodes;

protected:
    double scale_ = 1;
    QPointF off_;

    void paintEvent(QPaintEvent*) override {
        const theme::Screen screen;
        QPainter p(this);
        p.fillRect(rect(), theme::page(Qt::white));
        p.setRenderHint(QPainter::Antialiasing);
        nodes.clear();
        QPen pen(theme::page(QColor(30, 30, 30)), 1.6);
        p.setPen(pen);
        if (!ed_->root_) {
            p.drawText(rect(), Qt::AlignCenter, tx("Circuito vuoto: scegli un elemento e premi «+ Serie»"));
            return;
        }
        Size s = measure(*ed_->root_);
        double W = s.w + 2 * kLead + 40, H = s.h + 40;
        scale_ = std::min({1.4, width() / W, height() / H});
        off_ = QPointF((width() - W * scale_) / 2 + 20 * scale_, (height() - H * scale_) / 2 + 20 * scale_);
        p.translate(off_);
        p.scale(scale_, scale_);
        place(p, ed_->root_.get(), kLead, 0, font(), false, &nodes);
        p.setPen(pen);
        p.drawLine(QPointF(0, s.mid), QPointF(kLead, s.mid));
        p.drawLine(QPointF(kLead + s.w, s.mid), QPointF(2 * kLead + s.w, s.mid));
        p.setBrush(theme::page(Qt::white));
        p.drawEllipse(QPointF(0, s.mid), 4, 4);
        p.drawEllipse(QPointF(2 * kLead + s.w, s.mid), 4, 4);
        if (ed_->selected_) {
            p.setPen(QPen(theme::page(QColor(31, 119, 180)), 1.5, Qt::DashLine));
            p.setBrush(theme::page(QColor(31, 119, 180, 35)));
            p.drawRect(ed_->selected_->rect.adjusted(-3, -3, 3, 3));
        }
    }

    Node* nodeAt(QPointF pos) {
        QPointF q = (pos - off_) / scale_;
        Node* best = nullptr;
        for (Node* n : nodes)
            if (n->rect.contains(q) && (!best || n->rect.width() * n->rect.height() < best->rect.width() * best->rect.height()))
                best = n;
        return best;
    }
    void mousePressEvent(QMouseEvent* e) override {
        ed_->selected_ = nodeAt(e->position());
        ed_->updateInfo();
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (Node* n = nodeAt(e->position())) ed_->rename(n);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) ed_->deleteSelected();
        else QWidget::keyPressEvent(e);
    }

private:
    CircuitEditor* ed_;
};

// -------------------------------------------------------------- editor

CircuitEditor::CircuitEditor(QWidget* parent) : QWidget(parent) {
    view_ = new View(this);
    type_ = new QComboBox;
    for (const auto& t : sing::eis::elementTypes()) {
        if (t.prefix == "Q") continue;
        type_->addItem(QString("%1 – %2").arg(QString::fromStdString(t.prefix), tx(t.description.c_str())),
                       QString::fromStdString(t.prefix));
    }
    auto btn = [this](const QString& text, const QString& tip, auto slot) {
        auto* b = new QPushButton(text);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, slot);
        return b;
    };
    auto* grid = new QGridLayout;
    grid->addWidget(new QLabel(tx("Elemento:")), 0, 0);
    grid->addWidget(type_, 0, 1, 1, 3);
    grid->addWidget(btn(tx("+ Serie"), tx("Aggiunge l'elemento in serie alla selezione (o a tutto il circuito)"), [this] { add(Node::Ser); }), 1, 0);
    grid->addWidget(btn(tx("+ Parallelo"), tx("Aggiunge l'elemento in parallelo alla selezione (o a tutto il circuito)"),
                        [this] { add(Node::Par); }), 1, 1);
    grid->addWidget(btn(tx("Sostituisci"), tx("Sostituisce l'elemento selezionato con il tipo scelto"), [this] { replaceSelected(); }), 1, 2);
    grid->addWidget(btn(tx("Elimina"), tx("Elimina la selezione (tasto Canc)"), [this] { deleteSelected(); }), 1, 3);
    grid->addWidget(btn(tx("Gruppo ↑"), tx("Estende la selezione al gruppo serie/parallelo che la contiene"), [this] { selectParent(); }), 2, 0);
    grid->addWidget(btn(tx("Rinomina"), tx("Rinomina l'elemento selezionato (anche doppio clic)"), [this] { rename(selected_); }), 2, 1);
    grid->addWidget(btn(tx("Annulla"), tx("Annulla l'ultima modifica"), [this] { undo(); }), 2, 2);
    grid->addWidget(btn(tx("Svuota"), tx("Cancella tutto il circuito"), [this] { clear(); }), 2, 3);
    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setStyleSheet("color:#555");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addLayout(grid);
    lay->addWidget(view_, 1);
    lay->addWidget(info_);
    updateInfo();
}

void CircuitEditor::setCircuit(const QString& text) {
    try {
        if (text.trimmed().isEmpty()) root_.reset();
        else root_ = fromCircuit(sing::eis::Circuit(text.toStdString()).root());
    } catch (const sing::eis::CircuitError&) {
        return;
    }
    selected_ = nullptr;
    updateInfo();
    view_->update();
}

QString CircuitEditor::text() const { return root_ ? root_->toString() : QString(); }

CircuitEditor::Node* CircuitEditor::parentOf(Node* n) const {
    Node* found = nullptr;
    walk(root_.get(), [&](Node* p) {
        for (auto& c : p->children)
            if (c.get() == n) found = p;
    });
    return found;
}

void CircuitEditor::replace(Node* old, std::unique_ptr<Node> neu) {
    Node* p = parentOf(old);
    if (!p) {
        root_ = std::move(neu);
        return;
    }
    for (auto& c : p->children)
        if (c.get() == old) {
            c = std::move(neu);
            return;
        }
}

std::unique_ptr<CircuitEditor::Node> CircuitEditor::newLeaf() const {
    QString prefix = type_->currentData().toString();
    QSet<QString> used;
    walk(root_.get(), [&](Node* n) {
        if (n->kind == Node::El) used.insert(n->name);
    });
    int i = 0;
    while (used.contains(prefix + QString::number(i))) ++i;
    auto n = std::make_unique<Node>();
    n->name = prefix + QString::number(i);
    return n;
}

void CircuitEditor::normalize() {
    std::function<std::unique_ptr<Node>(std::unique_ptr<Node>)> norm = [&](std::unique_ptr<Node> n) {
        if (n->kind == Node::El) return n;
        std::vector<std::unique_ptr<Node>> kids;
        for (auto& c : n->children) {
            auto k = norm(std::move(c));
            if (k->kind == n->kind) {
                if (selected_ == k.get()) selected_ = n.get();
                for (auto& g : k->children) kids.push_back(std::move(g));
            } else {
                kids.push_back(std::move(k));
            }
        }
        n->children = std::move(kids);
        if (n->children.size() == 1) {
            auto only = std::move(n->children[0]);
            if (selected_ == n.get()) selected_ = only.get();
            return only;
        }
        return n;
    };
    if (root_) root_ = norm(std::move(root_));
}

void CircuitEditor::commit() {
    normalize();
    bool found = false;
    walk(root_.get(), [&](Node* n) {
        if (n == selected_) found = true;
    });
    if (!found) selected_ = nullptr;
    updateInfo();
    view_->update();
    if (root_) emit circuitChanged(text());
}

void CircuitEditor::pushHistory() {
    history_.push_back(text());
    if (history_.size() > 50) history_.erase(history_.begin());
}

void CircuitEditor::add(Node::Kind kind) {
    pushHistory();
    auto leaf = newLeaf();
    Node* leafPtr = leaf.get();
    if (!root_) {
        root_ = std::move(leaf);
    } else {
        Node* target = selected_ ? selected_ : root_.get();
        Node* parent = parentOf(target);
        if (parent && parent->kind == kind) {
            for (size_t i = 0; i < parent->children.size(); ++i)
                if (parent->children[i].get() == target) {
                    parent->children.insert(parent->children.begin() + static_cast<long>(i) + 1, std::move(leaf));
                    break;
                }
        } else {
            auto group = std::make_unique<Node>();
            group->kind = kind;
            std::unique_ptr<Node> t;
            if (!parent) t = std::move(root_);
            else
                for (auto& c : parent->children)
                    if (c.get() == target) t = std::move(c);
            group->children.push_back(std::move(t));
            group->children.push_back(std::move(leaf));
            if (!parent) root_ = std::move(group);
            else
                for (auto& c : parent->children)
                    if (!c) c = std::move(group);
        }
    }
    selected_ = leafPtr;
    commit();
}

void CircuitEditor::replaceSelected() {
    if (!selected_ || selected_->kind != Node::El) {
        QMessageBox::information(this, tx("Sostituisci"), tx("Seleziona un singolo elemento."));
        return;
    }
    pushHistory();
    auto leaf = newLeaf();
    Node* lp = leaf.get();
    replace(selected_, std::move(leaf));
    selected_ = lp;
    commit();
}

void CircuitEditor::deleteSelected() {
    if (!selected_) return;
    pushHistory();
    Node* parent = parentOf(selected_);
    if (!parent) {
        root_.reset();
    } else {
        auto& v = parent->children;
        v.erase(std::remove_if(v.begin(), v.end(), [this](auto& c) { return c.get() == selected_; }), v.end());
    }
    selected_ = parent;
    commit();
    if (!root_) emit circuitChanged(QString());
}

void CircuitEditor::selectParent() {
    if (!selected_) return;
    if (Node* p = parentOf(selected_)) selected_ = p;
    updateInfo();
    view_->update();
}

void CircuitEditor::rename(Node* n) {
    if (!n || n->kind != Node::El) return;
    QString prefix = prefixOf(n->name);
    bool ok = false;
    QString neu = QInputDialog::getText(this, tx("Rinomina elemento"),
                                        QString(tx("Nuovo nome (deve iniziare con «%1», es. %1ct):")).arg(prefix),
                                        QLineEdit::Normal, n->name, &ok)
                      .trimmed();
    if (!ok || neu == n->name) return;
    static const QRegularExpression re("^[A-Za-z][A-Za-z0-9_]*$");
    if (!re.match(neu).hasMatch() || prefixOf(neu) != prefix || neu == "p") {
        QMessageBox::warning(this, tx("Rinomina"), QString(tx("Nome non valido: deve iniziare con «%1».")).arg(prefix));
        return;
    }
    bool used = false;
    walk(root_.get(), [&](Node* x) {
        if (x->kind == Node::El && x->name == neu) used = true;
    });
    if (used) {
        QMessageBox::warning(this, tx("Rinomina"), QString(tx("Il nome «%1» è già usato.")).arg(neu));
        return;
    }
    pushHistory();
    n->name = neu;
    commit();
}

void CircuitEditor::undo() {
    if (history_.empty()) return;
    QString t = history_.back();
    history_.pop_back();
    setCircuit(t);
    if (t.isEmpty()) root_.reset();
    commit();
}

void CircuitEditor::clear() {
    if (!root_) return;
    pushHistory();
    root_.reset();
    selected_ = nullptr;
    updateInfo();
    view_->update();
    emit circuitChanged(QString());
}

void CircuitEditor::updateInfo() {
    QString what;
    if (!selected_) what = tx("nessuna (le aggiunte valgono per tutto il circuito)");
    else if (selected_->kind == Node::El) what = selected_->name;
    else what = (selected_->kind == Node::Ser ? tx("gruppo serie ") : tx("gruppo parallelo ")) + selected_->toString();
    info_->setText(tx("Selezione: ") + what);
}
