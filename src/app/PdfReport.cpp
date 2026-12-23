#include "app/PdfReport.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QDate>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QLocale>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <algorithm>
#include <cmath>
#include <set>

#include "app/Lang.h"
#include "app/LayoutWindow.h"
#include "app/MainWindow.h"
#include "app/PlotWidget.h"
#include "app/Project.h"
#include "app/Settings.h"
#include "core/richtext.h"

namespace pdf {
namespace {
constexpr double kMm = 96 / 25.4;
constexpr double kPt = 96 / 72.0;
const QSizeF kAnalysis(620, 430);  // picture of an analysis: it has no size of its own on paper

const char* const kWidths[] = {"own", "half", "full"};
}  // namespace

// ------------------------------------------------------------------ choices

QJsonObject toJson(const Spec& s) {
    QJsonArray items;
    for (const Item& i : s.items) {
        QJsonObject o{{"kind", i.kind}};
        if (i.id) o["id"] = QString::number(i.id);
        if (!i.caption.isEmpty()) o["caption"] = i.caption;
        if (!i.text.isEmpty()) o["text"] = i.text;
        if (i.width != Item::AsIs) o["width"] = kWidths[std::clamp(i.width, 0, 2)];
        if (i.kind == "sheet") {
            QJsonArray c;
            for (quint64 id : i.columns) c.append(QString::number(id));
            o["rows"] = i.rows;
            o["digits"] = i.digits;
            o["columns"] = c;
        }
        if (i.kind == "analysis") {
            QJsonArray v;
            for (int k : i.views) v.append(k);
            o["views"] = v;
            o["table"] = i.table;
            o["digits"] = i.digits;
        }
        items.append(o);
    }
    return {{"title", s.title}, {"author", s.author}, {"date", s.date}, {"landscape", s.landscape}, {"paper", s.paper}, {"items", items}};
}

Spec fromJson(const QJsonObject& o) {
    Spec s;
    s.title = o["title"].toString();
    s.author = o["author"].toString();
    s.date = o["date"].toBool(true);
    s.landscape = o["landscape"].toBool();
    s.paper = o["paper"].toString() == "Letter" ? "Letter" : "A4";
    for (const auto& v : o["items"].toArray()) {
        const QJsonObject j = v.toObject();
        Item i;
        i.kind = j["kind"].toString();
        i.id = j["id"].toString().toULongLong();
        i.caption = j["caption"].toString();
        i.text = j["text"].toString();
        for (int k = 0; k < 3; ++k)
            if (j["width"].toString() == QLatin1String(kWidths[k])) i.width = k;
        i.rows = std::max(0, j["rows"].toInt(i.rows));
        i.digits = std::clamp(j["digits"].toInt(i.digits), 2, 15);
        for (const auto& c : j["columns"].toArray()) i.columns.append(c.toString().toULongLong());
        if (j.contains("views")) {
            i.views.clear();
            for (const auto& k : j["views"].toArray()) i.views.append(k.toInt());
        }
        i.table = j["table"].toBool(true);
        s.items.append(i);
    }
    return s;
}

Spec saved(const Project& p) { return fromJson(p.reportChoices); }

void keep(Project& p, const Spec& s) {
    const QJsonObject o = toJson(s);
    if (o == p.reportChoices) return;
    p.reportChoices = o;
    p.setModified();
}

Spec suggested(const Project& p) {
    Spec s;
    std::set<quint64> inside;  // graphs already seen in a layout
    auto add = [&](const char* kind, quint64 id) {
        Item i;
        i.kind = kind;
        i.id = id;
        s.items.append(i);
    };
    for (const auto& n : p.notes)
        if (!n->text.trimmed().isEmpty()) add("note", n->id);
    for (const auto& l : p.layouts) {
        if (l->items.isEmpty()) continue;
        for (const LayoutItem& i : l->items) inside.insert(i.graph);
        add("layout", l->id);
    }
    for (const auto& g : p.graphs)
        if (!inside.count(g->id)) add("graph", g->id);
    for (const auto& a : p.analyses)
        if (a->kind != "chromtable") add("analysis", a->id);
    return s;
}

QString nameOf(const Project& p, const Item& i) {
    if (i.kind == "graph") return p.graph(i.id) ? p.graph(i.id)->name : QString();
    if (i.kind == "layout") return p.layout(i.id) ? p.layout(i.id)->name : QString();
    if (i.kind == "analysis") return p.analysis(i.id) ? p.analysis(i.id)->name : QString();
    if (i.kind == "sheet") return p.sheet(i.id) ? qs(p.sheet(i.id)->name) : QString();
    if (i.kind == "note") return p.note(i.id) ? p.note(i.id)->name : QString();
    if (i.kind == "log") return i.caption;
    if (i.kind == "break") return tx("Pagina nuova");
    const QString first = i.text.trimmed().section('\n', 0, 0);
    return !first.isEmpty() ? first : i.kind == "heading" ? tx("Titolo") : i.kind == "text" ? tx("Testo") : QString();
}

// ----------------------------------------------------------------- numbers

QString plainNumber(double v, int digits) {
    if (std::isnan(v)) return {};
    if (std::isinf(v)) return v > 0 ? "∞" : "−∞";
    QString s = QString::number(v, 'g', digits);
    const int e = static_cast<int>(s.indexOf('e'));
    QString power;
    if (e >= 0) {
        static const QString up = "⁰¹²³⁴⁵⁶⁷⁸⁹";
        const int n = s.mid(e + 1).toInt();
        for (QChar c : QString::number(std::abs(n))) power += up[c.digitValue()];
        power = "·10" + QString(n < 0 ? "⁻" : "") + power;
        s = s.left(e);
    }
    s.replace('-', "−");
    return prefs::inSheet(s) + power;
}

QString withError(double v, double e, int digits) {
    if (!std::isfinite(v) || !std::isfinite(e) || e <= 0) return plainNumber(v, digits);
    // two digits of the error, and the value down to the same place
    const int place = static_cast<int>(std::floor(std::log10(e))) - 1;
    const int top = v != 0 ? static_cast<int>(std::floor(std::log10(std::fabs(v)))) : place;
    const int power = std::max(top, place + 1);
    const bool scientific = power < -4 || power > 5;
    const double scale = scientific ? std::pow(10.0, power) : 1;
    const int decimals = std::clamp(scientific ? power - place : -place, 0, 15);
    const double step = std::pow(10.0, scientific ? 0 : std::max(place, 0));
    auto write = [&](double x) {
        QString s = QString::number(std::round(x / scale / step) * step, 'f', 0);
        if (step == 1) s = QString::number(x / scale, 'f', decimals);
        return prefs::inSheet(s.replace('-', "−"));
    };
    const QString both = write(v) + " ± " + write(e);
    return scientific ? "(" + both + ")" + plainNumber(scale, 1).mid(1) : both;
}

// ----------------------------------------------------------------- sources

Sources::Sources(MainWindow& mw) : mw_(mw), graph_(std::make_unique<PlotWidget>()) {
    Project* p = mw.project();
    graph_->setProvider([p](const SeriesSpec& s, PlotWidget::Data& d) { return p->seriesData(s, d); });
    emit p->aboutToWrite();  // the analyses as they are in their windows
}

Sources::~Sources() = default;

LayoutView* Sources::layout(quint64 id) {
    auto& l = layouts_[id];
    if (!l) l = std::make_unique<LayoutView>(mw_.project(), id);
    return l.get();
}

AnalysisView* Sources::analysis(quint64 id) {
    auto& a = analyses_[id];
    if (!a)
        if (const AnalysisSpec* s = mw_.project()->analysis(id)) {
            a.reset(mw_.makeView(s->kind, s->state["sheet"].toString().toULongLong()));
            if (auto* v = dynamic_cast<AnalysisView*>(a.get()); v && s->state.size() > 1) v->restore(s->state);
        }
    return dynamic_cast<AnalysisView*>(a.get());
}

// ------------------------------------------------------------------- pages

namespace {

QFont font(double pt, bool bold = false) {
    QFont f = QApplication::font();
    f.setPixelSize(static_cast<int>(std::lround(pt * kPt)));
    f.setBold(bold);
    f.setHintingPreference(QFont::PreferNoHinting);  // the same widths at every zoom
    return f;
}

// H/d2/dO as the graphs write it
QString rich(const QString& s) {
    QString h;
    for (const auto& r : sing::richText(ss(s))) {
        QString t = qs(r.text).toHtmlEscaped();
        if (r.level) t = r.level < 0 ? "<sub>" + t + "</sub>" : "<sup>" + t + "</sup>";
        if (r.bold) t = "<b>" + t + "</b>";
        if (r.italic) t = "<i>" + t + "</i>";
        h += t;
    }
    return h;
}

using Text = std::shared_ptr<QTextDocument>;

Text text(const QString& html, double width, double pt, bool plain = false, Qt::Alignment align = Qt::AlignLeft) {
    auto d = std::make_shared<QTextDocument>();
    d->setDocumentMargin(0);
    d->setDefaultFont(font(pt));
    QTextOption o;
    o.setAlignment(align);
    o.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    d->setDefaultTextOption(o);
    if (plain) d->setPlainText(html);
    else d->setHtml(html);
    if (width > 0) d->setTextWidth(width);
    return d;
}

void draw(QPainter& p, const Text& d, QPointF at, double from = 0, double to = -1) {
    p.save();
    p.translate(at.x(), at.y() - from);
    QAbstractTextDocumentLayout::PaintContext c;
    c.palette.setColor(QPalette::Text, Qt::black);  // on paper, whatever the theme
    if (to >= 0) {
        c.clip = QRectF(0, from, d->size().width(), to - from);
        p.setClipRect(c.clip, Qt::IntersectClip);
    }
    d->documentLayout()->draw(&p, c);
    p.restore();
}

// Lines of a text, tables included, from top to bottom.
QVector<QPair<double, double>> lines(const Text& d) {
    QVector<QPair<double, double>> out;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
        const QRectF r = d->documentLayout()->blockBoundingRect(b);
        for (int k = 0; k < b.layout()->lineCount(); ++k) {
            const QTextLine l = b.layout()->lineAt(k);
            out.append({r.top() + l.y(), r.top() + l.y() + l.height()});
        }
    }
    return out;
}

struct Table {
    struct Col {
        QString head, unit, note;  // head as written in the sheet
        bool right = true;
        QStringList cells;
        std::set<int> out;  // cells left out of the analyses
        double width = 0;
    };
    QVector<Col> cols;
    int rows = 0;
};

}  // namespace

class Composer {
public:
    Composer(Document& d, Sources& s) : d_(d), s_(s), p_(*s.mw().project()) {
        const double top = 18 * kMm, side = 20 * kMm;
        x_ = side;
        w_ = d.page_.width() - 2 * side;
        top_ = top;
        bottom_ = d.page_.height() - 20 * kMm;
        newPage();
    }

    void run() {
        const Spec& s = d_.spec_;
        head();
        for (const Item& i : s.items) {
            if (i.kind != "graph" && i.kind != "layout" && i.kind != "analysis") rowOpen_ = false;
            const QString name = nameOf(p_, i);
            started_ = -1;
            if (name.isEmpty()) ++d_.missing_;
            else if (i.kind == "graph") graph(i, name);
            else if (i.kind == "layout") layout(i, name);
            else if (i.kind == "analysis") analysis(i, name);
            else if (i.kind == "sheet") sheet(i, name);
            else if (i.kind == "note") {
                heading(i.caption.isEmpty() ? name : i.caption, 12);
                flow(text(p_.note(i.id)->text, w_, 10, true));
            } else if (i.kind == "log") {
                heading(i.caption, 12);
                flow(text(i.text, w_, 9.5));
            } else if (i.kind == "heading") heading(i.text, 15);
            else if (i.kind == "text") flow(text(i.text, w_, 10, true));
            else if (i.kind == "break" && (!d_.pages_.back().isEmpty() || !heads_.isEmpty())) {
                room(0);
                newPage();
            }
            d_.where_.append(started_ >= 0 ? started_ : d_.pages() - 1);
        }
        room(0);
        // a page opened for nothing
        if (d_.pages() > 1 && d_.pages_.back().isEmpty()) d_.pages_.removeLast();
        for (int& k : d_.where_) k = std::min(k, d_.pages() - 1);
        foot();
    }

private:
    Document& d_;
    Sources& s_;
    Project& p_;
    double x_, w_, top_, bottom_, y_ = 0;
    int figures_ = 0, tables_ = 0, started_ = -1;
    QVector<Text> heads_;  // titles waiting for what follows, not to be left alone at the end of a page
    bool rowOpen_ = false;  // room on the right of a picture half as wide
    int rowPage_ = 0;
    double rowTop_ = 0;

    void newPage() {
        d_.pages_.append(QVector<Document::Op>());
        y_ = top_;
        rowOpen_ = false;
    }
    void add(Document::Op op) {
        d_.pages_.back().append(std::move(op));
        if (started_ < 0) started_ = d_.pages() - 1;
    }
    double left() const { return bottom_ - y_; }

    // Space for something this high, after the titles that wait for it.
    void room(double need) {
        double h = 0;
        for (const Text& t : heads_) h += t->size().height() + 5 * kMm;
        if (y_ > top_ && h + need > left()) newPage();
        for (const Text& t : heads_) {
            if (y_ > top_) y_ += 3 * kMm;
            const QPointF at(x_, y_);
            add([t, at](QPainter& p) { draw(p, t, at); });
            y_ += t->size().height() + 2 * kMm;
        }
        heads_.clear();
    }

    void head() {
        const Spec& s = d_.spec_;
        if (!s.title.trimmed().isEmpty()) {
            const Text t = text("<b>" + rich(s.title.trimmed()) + "</b>", w_, 20);
            const QPointF at(x_, y_);
            add([t, at](QPainter& p) { draw(p, t, at); });
            y_ += t->size().height() + 1.5 * kMm;
        }
        QStringList under;
        if (!s.author.trimmed().isEmpty()) under << s.author.trimmed().toHtmlEscaped();
        if (s.date) under << QLocale(lang::current() == "it" ? QLocale::Italian : QLocale::English).toString(QDate::currentDate(), "d MMMM yyyy");
        if (!under.isEmpty()) {
            const Text t = text("<span style='color:#555'>" + under.join(" · ") + "</span>", w_, 10);
            const QPointF at(x_, y_);
            add([t, at](QPainter& p) { draw(p, t, at); });
            y_ += t->size().height() + 1.5 * kMm;
        }
        if (y_ > top_) {
            const QPointF a(x_, y_ + 1 * kMm), b(x_ + w_, y_ + 1 * kMm);
            add([a, b](QPainter& p) {
                p.setPen(QPen(QColor(120, 120, 120), 0.75));
                p.drawLine(a, b);
            });
            y_ += 6 * kMm;
        }
    }

    void foot() {
        const double y = d_.page_.height() - 13 * kMm;
        const int n = d_.pages();
        for (int k = 0; k < n; ++k) {
            const QRectF r(x_, y, w_, 5 * kMm);
            const QString title = d_.spec_.title.simplified();
            d_.pages_[k].append([=](QPainter& p) {
                p.setFont(font(8));
                p.setPen(QColor(110, 110, 110));
                if (k > 0) p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, QFontMetricsF(p.font()).elidedText(title, Qt::ElideRight, r.width() * 0.8));
                p.drawText(r, Qt::AlignRight | Qt::AlignVCenter, QString("%1 / %2").arg(k + 1).arg(n));
            });
        }
    }

    void heading(const QString& s, double pt) { heads_.append(text("<b>" + rich(s.simplified()) + "</b>", w_, pt)); }

    // A text on as many pages as it takes, cut between a line and the next.
    void flow(const Text& t) {
        const double all = t->size().height();
        const auto ls = lines(t);
        if (ls.isEmpty()) return;
        room(std::min(all, 45.0));
        double from = 0;
        while (from < all - 0.5) {
            double to = all;
            if (to - from > left()) {
                to = from;
                for (const auto& a : ls) {
                    const double cut = a.second;
                    if (cut <= from || cut - from > left()) continue;
                    if (std::none_of(ls.begin(), ls.end(), [cut](const auto& b) { return b.first < cut - 0.5 && b.second > cut + 0.5; })) to = std::max(to, cut);
                }
                if (to <= from) {
                    if (y_ > top_) {
                        newPage();
                        continue;
                    }
                    to = std::min(all, from + left());  // a single thing longer than a page
                }
            }
            const QPointF at(x_, y_);
            add([=](QPainter& p) { draw(p, t, at, from, to); });
            y_ += to - from;
            from = to;
            if (from < all - 0.5) newPage();
        }
        y_ += 4 * kMm;
    }

    // ---- pictures

    void picture(int width, QSizeF own, const QString& caption, const std::function<void(QPainter&, const QRectF&)>& render) {
        if (own.isEmpty()) return;
        const double gap = 5 * kMm;
        const double cell = width == Item::Half ? (w_ - gap) / 2 : w_;
        const QString words = QString("<b>%1 %2.</b> ").arg(tx("Figura")).arg(++figures_) + rich(caption);
        const bool one = text(words, -1, 9)->idealWidth() < cell;  // on a line of its own: under the middle
        const Text c = text(words, cell, 9, false, one ? Qt::AlignHCenter : Qt::AlignLeft);
        const double under = c->size().height() + 1.5 * kMm;
        double k = width == Item::AsIs ? std::min(1.0, cell / own.width()) : cell / own.width();
        k = std::min(k, (bottom_ - top_ - under) / own.height());
        const QSizeF size = own * k;
        const double h = size.height() + under;
        double x = x_ + (cell - size.width()) / 2, y;
        if (width == Item::Half && rowOpen_ && heads_.isEmpty() && rowPage_ == d_.pages() && rowTop_ + h <= bottom_ + 0.5) {
            y = rowTop_;
            x += cell + gap;
            rowOpen_ = false;
            y_ = std::max(y_, y + h + 5 * kMm);
        } else {
            room(h);
            y = y_;
            rowOpen_ = width == Item::Half;
            rowPage_ = d_.pages();
            rowTop_ = y_;
            y_ += h + 5 * kMm;
        }
        const double cx = width == Item::Half && x > x_ + cell ? x_ + cell + gap : x_;
        add([=](QPainter& p) {
            p.save();
            p.translate(x, y);
            p.scale(k, k);
            render(p, QRectF(QPointF(0, 0), own));
            p.restore();
            draw(p, c, {cx, y + size.height() + 1.5 * kMm});
        });
    }

    void graph(const Item& i, const QString& name) {
        GraphSpec* g = p_.graph(i.id);
        PlotWidget* w = s_.graph();
        picture(i.width, g->pageSize(), i.caption.isEmpty() ? name : i.caption, [g, w](QPainter& p, const QRectF& r) {
            w->setGraph(g);
            w->render(p, r);
        });
    }

    void layout(const Item& i, const QString& name) {
        LayoutView* v = s_.layout(i.id);
        picture(i.width, v->pictureSize(), i.caption.isEmpty() ? name : i.caption, [v](QPainter& p, const QRectF& r) { v->render(p, r); });
    }

    void analysis(const Item& i, const QString& name) {
        AnalysisView* v = s_.analysis(i.id);
        if (!v) return;
        const QString caption = i.caption.isEmpty() ? name : i.caption;
        const auto pics = v->pictures();
        for (int k = 0; k < pics.size(); ++k) {
            if (!i.views.contains(k)) continue;
            Picture* pic = pics[k].second;
            picture(i.width, kAnalysis, i.views.size() > 1 ? caption + " — " + pics[k].first : caption, [pic](QPainter& p, const QRectF& r) { pic->render(p, r); });
        }
        const auto results = v->results();
        if (!i.table || results.isEmpty()) return;
        Table t;
        QString what = QString(tx("Risultati di %1")).arg(caption);
        if (const QString c = p_.analysis(i.id)->state["circuit"].toString(); !c.isEmpty()) what += ": " + c;
        const bool many = std::all_of(results.begin(), results.end(), [](const AnalysisResult& r) { return !r.of.isEmpty(); });
        if (many) {
            // a row for each peak, a column for each quantity
            t.cols.append({tx("Picco"), "", "", false, {}, {}, 0});
            for (const AnalysisResult& r : results) {
                int row = static_cast<int>(t.cols[0].cells.indexOf(r.of));
                if (row < 0) {
                    row = static_cast<int>(t.cols[0].cells.size());
                    t.cols[0].cells << r.of;
                }
                QString q = r.name;
                if (q.endsWith(" " + r.of)) q.chop(r.of.size() + 1);
                auto c = std::find_if(t.cols.begin() + 1, t.cols.end(), [&](const Table::Col& x) { return x.head == q && x.unit == r.unit; });
                if (c == t.cols.end()) {
                    t.cols.append({q, r.unit, "", true, {}, {}, 0});
                    c = t.cols.end() - 1;
                }
                while (c->cells.size() <= row) c->cells << QString();
                c->cells[row] = withError(r.value, r.error, i.digits);
            }
            t.rows = static_cast<int>(t.cols[0].cells.size());
        } else {
            t.cols = {{tx("Grandezza"), "", "", false, {}, {}, 0}, {tx("Valore"), "", "", true, {}, {}, 0}, {tx("Unità"), "", "", false, {}, {}, 0}};
            for (const AnalysisResult& r : results) {
                t.cols[0].cells << r.name;
                t.cols[1].cells << (std::isnan(r.value) ? "—" : withError(r.value, r.error, i.digits));
                t.cols[2].cells << (r.unit == "-" ? QString() : r.unit);
            }
            t.rows = static_cast<int>(results.size());
        }
        table(std::move(t), what);
    }

    // ---- tables

    void sheet(const Item& i, const QString& name) {
        const sing::Worksheet& w = *p_.sheet(i.id);
        QVector<const sing::Column*> cols;
        size_t n = 0;
        for (const auto& c : w.columns) {
            bool some = i.columns.contains(c.id);
            if (i.columns.isEmpty())
                for (size_t k = 0; k < c.size() && !some; ++k) some = c.kind == sing::ColumnKind::Text ? !c.text[k].empty() : !std::isnan(c.data[k]) || sing::markOf(c.data[k]) != sing::Mark::None;
            if (!some) continue;
            cols.append(&c);
            n = std::max(n, c.size());
        }
        if (cols.isEmpty()) return;
        std::vector<size_t> rows;
        size_t seen = 0;
        for (size_t k = 0; k < n; ++k) {
            if (cols[0]->isFiltered(k)) continue;
            ++seen;
            if (i.rows == 0 || rows.size() < static_cast<size_t>(i.rows)) rows.push_back(k);
        }
        Table t;
        t.rows = static_cast<int>(rows.size());
        for (const sing::Column* c : cols) {
            Table::Col o;
            o.head = qs(c->displayName());
            const auto u = c->parsedUnit();
            o.unit = u.ok ? qs(u.unit.pretty()) : qs(c->unit);
            if (c->reference) o.unit += " vs " + qs(c->reference->shown.name);
            o.note = qs(c->comment);
            o.right = c->kind == sing::ColumnKind::Number;
            for (size_t k : rows) {
                if (!o.right) o.cells << qs(c->textAt(k)).simplified();
                else if (const double v = c->value(k); c->type == sing::NumberType::Float && (std::isfinite(v) || std::isinf(v))) o.cells << plainNumber(v, i.digits);
                else o.cells << prefs::inSheet(qs(c->numberText(k, false)));
                if (o.right && c->isMasked(k)) o.out.insert(static_cast<int>(o.cells.size()) - 1);
            }
            t.cols.append(o);
        }
        QString what = i.caption.isEmpty() ? name : i.caption;
        if (rows.size() < seen) what += " " + QString(tx("(prime %1 righe su %2)")).arg(rows.size()).arg(seen);
        table(std::move(t), what);
    }

    void table(Table made, const QString& caption) {
        auto t = std::make_shared<Table>(std::move(made));
        const QFont f = font(8.5);
        const QFontMetricsF m(f);
        const double pad = 2 * kMm, rowH = std::ceil(m.height() + 1.6 * kMm);
        const bool notes = std::any_of(t->cols.begin(), t->cols.end(), [](const Table::Col& c) { return !c.note.isEmpty(); });
        QVector<Text> heads;
        for (Table::Col& c : t->cols) {
            while (c.cells.size() < t->rows) c.cells << QString();
            double wide = 0;
            for (const QString& s : c.cells) wide = std::max(wide, m.horizontalAdvance(s));
            QString h = "<b>" + rich(c.head) + "</b>";
            if (!c.unit.isEmpty()) h += "<br>" + c.unit.toHtmlEscaped();
            if (notes && !c.note.isEmpty()) h += "<br><span style='color:#555'>" + rich(c.note) + "</span>";
            const Qt::Alignment a = c.right ? Qt::AlignRight : Qt::AlignLeft;
            // a long title goes on more lines rather than making the column wide
            const Text loose = text(h, -1, 8.5, false, a);
            double word = 0;
            for (const QString& s : loose->toPlainText().split(QRegularExpression("\\s+"))) word = std::max(word, QFontMetricsF(font(8.5, true)).horizontalAdvance(s));
            wide = std::max({wide, std::min(word, 0.3 * w_), std::min(loose->idealWidth(), 24 * kMm)}) + 1;
            c.width = std::min(wide, 0.45 * w_) + 2 * pad;
            heads.append(text(h, c.width - 2 * pad, 8.5, false, a));
        }
        // as many columns as fit; the others follow, after the first one again
        QVector<QVector<int>> parts;
        for (int k = 0; k < t->cols.size();) {
            QVector<int> part;
            double x = 0;
            if (k > 0) part << 0, x = t->cols[0].width;
            do {
                part << k;
                x += t->cols[k++].width;
            } while (k < t->cols.size() && x + t->cols[k].width <= w_ + 0.5);
            parts << part;
        }
        const QString number = QString("%1 %2").arg(tx("Tabella")).arg(++tables_);
        const Text first = text("<b>" + number + ".</b> " + rich(caption), w_, 9);
        const Text again = text("<b>" + number + "</b> " + tx("(segue)"), w_, 9);
        bool begun = false;
        for (const QVector<int>& part : parts) {
            double headH = 0, x = 0;
            for (int k : part) headH = std::max(headH, heads[k]->size().height()), x += t->cols[k].width;
            headH += 1.6 * kMm;
            const double wide = x;
            for (int from = 0; from < t->rows || (from == 0 && t->rows == 0);) {
                const Text title = begun ? again : first;
                const double above = title->size().height() + 1.2 * kMm + headH;
                // a short one stays whole; of the others at least three rows
                const double rest = above + (t->rows - from) * rowH + 1;
                room(rest < 0.35 * (bottom_ - top_) ? rest : above + std::min(3, t->rows - from) * rowH + 1);
                const int fit = std::max(1, static_cast<int>((left() - above) / rowH));
                const int to = std::min(t->rows, from + fit);
                const double y = y_, x0 = x_;
                add([=](QPainter& p) {
                    draw(p, title, {x0, y});
                    double top = y + title->size().height() + 1.2 * kMm;
                    auto rule = [&](double at, double thick) {
                        p.setPen(QPen(Qt::black, thick));
                        p.drawLine(QPointF(x0, at), QPointF(x0 + wide, at));
                    };
                    rule(top, 1.1);
                    double cx = x0;
                    for (int k : part) {
                        draw(p, heads[k], {cx + pad, top + headH - 0.8 * kMm - heads[k]->size().height()});
                        cx += t->cols[k].width;
                    }
                    top += headH;
                    rule(top, 0.6);
                    const QFontMetricsF fm(f);
                    cx = x0;
                    for (int k : part) {
                        const Table::Col& c = t->cols[k];
                        for (int r = from; r < to; ++r) {
                            QFont mine = f;
                            const bool out = c.out.count(r) > 0;
                            mine.setStrikeOut(out);
                            p.setFont(mine);
                            p.setPen(out ? QColor(140, 140, 140) : QColor(Qt::black));
                            p.drawText(QRectF(cx + pad, top + (r - from) * rowH, c.width - 2 * pad, rowH), Qt::AlignVCenter | Qt::TextSingleLine | (c.right ? Qt::AlignRight : Qt::AlignLeft),
                                       fm.elidedText(c.cells[r], Qt::ElideRight, c.width - 2 * pad + 0.5));
                        }
                        cx += c.width;
                    }
                    rule(top + (to - from) * rowH + 0.5, 1.1);
                });
                begun = true;
                y_ += above + (to - from) * rowH + 5 * kMm;
                from = to;
                if (t->rows == 0) break;
            }
        }
    }
};

Document::Document(Sources& sources, const Spec& spec) : spec_(spec) {
    const QSizeF mm = spec.paper == "Letter" ? QSizeF(215.9, 279.4) : QSizeF(210, 297);
    page_ = (spec.landscape ? mm.transposed() : mm) * kMm;
    Composer(*this, sources).run();
}

void Document::paint(QPainter& p, int page) const {
    if (page < 0 || page >= pages()) return;
    p.setRenderHint(QPainter::Antialiasing);
    for (const Op& op : pages_[page]) {
        p.save();
        op(p);
        p.restore();
    }
}

bool Document::write(const QString& path, QString* err) const {
    QSaveFile file(path);  // the one of before stays whole until this is complete
    file.setDirectWriteFallback(true);
    bool ok = file.open(QIODevice::WriteOnly);
    if (ok) {
        QPdfWriter w(&file);
        w.setResolution(1200);
        w.setCreator("Singularity " SINGULARITY_VERSION);
        w.setTitle(spec_.title);
        const QSizeF mm = (spec_.landscape ? page_.transposed() : page_) / kMm;
        w.setPageLayout(QPageLayout(QPageSize(mm, QPageSize::Millimeter, QString(), QPageSize::ExactMatch), spec_.landscape ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF()));
        QPainter p;
        ok = p.begin(&w);
        for (int k = 0; ok && k < pages(); ++k) {
            if (k > 0) ok = w.newPage();
            p.save();
            p.scale(1200 / 96.0, 1200 / 96.0);
            paint(p, k);
            p.restore();
        }
        if (ok) ok = p.end();
    }
    ok = ok && file.commit();
    if (!ok && err) *err = tx("Impossibile scrivere ") + path;
    return ok;
}

}  // namespace pdf
