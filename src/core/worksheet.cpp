#include "core/worksheet.h"

#include "core/tables.h"
#include "core/i18n.h"
#include "core/ascii.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <type_traits>

#include "core/expr.h"

namespace sing {

namespace {
std::atomic<uint64_t> gNextId{1};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(sing::ascii::toLower(static_cast<unsigned char>(c)));
    return s;
}

std::string letters(int n) {  // 0 -> A, 25 -> Z, 26 -> AA
    std::string s;
    ++n;
    while (n > 0) {
        int r = (n - 1) % 26;
        s.insert(s.begin(), static_cast<char>('A' + r));
        n = (n - 1) / 26;
    }
    return s;
}
}  // namespace

uint64_t newObjectId() { return gNextId++; }
void reserveObjectId(uint64_t used) {
    uint64_t cur = gNextId.load();
    while (used >= cur && !gNextId.compare_exchange_weak(cur, used + 1)) {
    }
}

const char* roleTag(ColumnRole r) {
    switch (r) {
    case ColumnRole::X: return "X";
    case ColumnRole::Y: return "Y";
    case ColumnRole::Z: return "Z";
    case ColumnRole::XErr: return "xEr±";
    case ColumnRole::YErr: return "yEr±";
    case ColumnRole::Label: return "L";
    default: return "–";
    }
}

// i18n: begin (texts translated where shown)
const char* roleName(ColumnRole r) {
    switch (r) {
    case ColumnRole::X: return "X";
    case ColumnRole::Y: return "Y";
    case ColumnRole::Z: return "Z";
    case ColumnRole::XErr: return "Errore X";
    case ColumnRole::YErr: return "Errore Y";
    case ColumnRole::Label: return "Etichetta";
    default: return "Ignora";
    }
}
// i18n: end

// ---------------------------------------------------------------- numbers

namespace {
// Nearest number with 11 bits of mantissa (ties to even), as IEEE binary16.
double toHalf(double x) {
    int e = 0;
    std::frexp(x, &e);
    const double step = std::ldexp(1.0, std::max(e - 11, -24));
    return std::nearbyint(x / step) * step;
}
}  // namespace

bool fitNumber(Quad& x, NumberType type, int bits) {
    if (isnan(x)) return true;
    if (type == NumberType::Integer) {
        if (!isfinite(x)) { x = kNaN; return false; }
        x = round(x);
        // 128 bits: as far as a Quad keeps every digit, 2^106 (31 digits)
        const Quad top = std::ldexp(1.0, bits >= 128 ? 106 : bits - 1);
        if (x >= top || x < -top) { x = kNaN; return false; }
        if (x.hi == 0) x = 0.0;  // no -0
        return true;
    }
    if (bits >= 128 || !isfinite(x)) return true;
    double h = x.hi;
    if (bits < 64) {
        // the low half only matters to tell a tie from its neighbours
        if (x.lo != 0) h = std::nextafter(h, x.lo > 0 ? HUGE_VAL : -HUGE_VAL);
        if (bits == 32) h = std::fabs(h) < 3.5e38 ? static_cast<double>(static_cast<float>(h)) : HUGE_VAL;
        else h = toHalf(h);
        if (std::fabs(h) > (bits == 32 ? 3.4028234663852886e38 : 65504.0)) { x = kNaN; return false; }
    }
    x = h;
    return true;
}

std::string formatName(NumberType type, int bits) {
    if (type == NumberType::Integer) return loc("Intero a ") + std::to_string(bits) + " bit";
    const char* n = bits == 16 ? "Draft" : bits == 32 ? "Single" : bits == 64 ? "Double" : "Quad";
    return std::string(n) + " (" + std::to_string(bits) + " bit)";
}

// ---------------------------------------------------------------- Column

std::string Column::axisLabel() const {
    std::string n = displayName();
    UnitParse up = parsedUnit();
    std::string u = up.ok ? up.unit.pretty() : unit;
    if (reference) u += " vs " + reference->shown.name;
    return u.empty() ? n : n + " (" + u + ")";
}

std::string Column::fileLabel() const {
    const std::string n = displayName() + (reference ? " vs " + reference->shown.name : std::string());
    const UnitParse up = parsedUnit();
    const std::string u = up.ok ? up.unit.pretty() : unit;
    return u.empty() ? n : n + " (" + u + ")";
}

// ---------------------------------------------------- reference electrode

namespace {

bool sameCell(const Quad& a, const Quad& b) {
    if (isnan(a) || isnan(b)) return isnan(a) && isnan(b) && markOf(a) == markOf(b);
    return a == b;
}

}  // namespace

bool Column::isPotential() const {
    static const Dim volt = parseUnit("V").unit.dim;
    if (kind != ColumnKind::Number || unit.empty()) return false;
    const UnitParse u = parsedUnit();
    return u.ok && u.unit.dim == volt;
}

void Column::takeOriginals() {
    if (!reference) return;
    if (!isPotential()) {
        reference.reset();
        return;
    }
    reference->factor = parsedUnit().unit.factor;
    reference->original.resize(data.size());
    for (size_t r = 0; r < data.size(); ++r)
        reference->original[r] = markOf(data[r]) == Mark::Complex && r < cx.size() ? cx[r].re : quad(r);
}

void Column::applyReference() {
    if (!reference) return;
    const Quad shift = reference->shift() / quadFactor(reference->factor);
    for (size_t r = 0; r < std::min(data.size(), reference->original.size()); ++r) {
        Quad q = reference->original[r];
        if (isfinite(q)) q = q + shift;
        if (!isnan(q)) fitNumber(q, type, bits);
        if (markOf(data[r]) == Mark::Complex && r < cx.size()) cx[r].re = q;
        else setQuad(r, q);
    }
}

void Column::syncReference() {
    if (!reference) return;
    if (!isPotential()) {
        dropReference();
        return;
    }
    // another unit written over the same numbers: they are the originals in that unit
    if (const double f = parsedUnit().unit.factor; f != reference->factor) {
        reference->factor = f;
        applyReference();
    }
    const Quad shift = reference->shift() / quadFactor(reference->factor);
    reference->original.resize(data.size(), Quad(kNaN));
    for (size_t r = 0; r < data.size(); ++r) {
        Quad& o = reference->original[r];
        const Quad now = markOf(data[r]) == Mark::Complex && r < cx.size() ? cx[r].re : quad(r);
        Quad q = o;
        if (isfinite(q)) q = q + shift;
        if (!isnan(q)) fitNumber(q, type, bits);
        if (!sameCell(q, now)) o = isfinite(now) ? now - shift : now;
    }
}

// The filter follows the potentials: the same rows as before.
static void moveFilter(Column& c, double by) {
    if (!c.filter) return;
    c.filter->a += by;
    c.filter->b += by;
    for (double& v : c.filter->numbers) v += by;
}

void Column::dropReference() {
    if (!reference) return;
    if (kind == ColumnKind::Number) {
        const double before = (reference->shift() / quadFactor(reference->factor)).hi;
        reference->shown = reference->measured;
        applyReference();
        moveFilter(*this, (reference->shift() / quadFactor(reference->factor)).hi - before);
    }
    reference.reset();
}

void Column::chooseReference(const Electrode& e, double pH, double kelvin) {
    dropReference();
    if (!isPotential()) return;
    reference = ReferenceState{e, e, pH, kelvin, {}, 1};
    takeOriginals();
}

void Column::changeReference(const Electrode& e, double pH, double kelvin) {
    if (!reference) return;
    const double before = (reference->shift() / quadFactor(reference->factor)).hi;
    reference->shown = e;
    reference->pH = pH;
    reference->kelvin = kelvin;
    applyReference();
    moveFilter(*this, (reference->shift() / quadFactor(reference->factor)).hi - before);
}

double Column::value(size_t row) const { return row < data.size() ? data[row] : kNaN; }

void Column::setValue(size_t row, double v) {
    setQuad(row, v);
}

Quad Column::quad(size_t row) const {
    if (row >= data.size()) return kNaN;
    const double h = data[row], l = wide() && row < lo.size() ? lo[row] : 0.0;
    return h + l == h ? Quad(h, l) : Quad(h);
}

void Column::setQuad(size_t row, const Quad& v) {
    if (row >= data.size()) data.resize(row + 1, kNaN);
    data[row] = v.hi;
    if (wide()) {
        lo.resize(data.size(), 0.0);
        lo[row] = v.lo;
    }
}

void Column::setCellFormula(size_t row, const std::string& f) {
    if (f.empty()) {
        if (row < cellFormulas.size()) cellFormulas[row].clear();
        return;
    }
    if (row >= data.size()) setValue(row, kNaN);
    if (row >= cellFormulas.size()) cellFormulas.resize(row + 1);
    cellFormulas[row] = f;
}

void Column::setComplex(size_t row, const CQuad& z) {
    setQuad(row, z.im.hi == 0 ? z.re : Quad(marked(Mark::Complex)));
    if (z.im.hi == 0) return;
    cx.resize(std::max(cx.size(), data.size()));
    cx[row] = z;
}

bool Column::setNumberText(size_t row, const std::string& text) {
    CQuad z;
    if (parseComplex(text, z)) {
        setComplex(row, z);
        return true;
    }
    if (text != "NaN" && text != "DIV/0") return false;
    setQuad(row, marked(text == "NaN" ? Mark::NotANumber : Mark::DivZero));
    return true;
}

Column::Fit Column::fit() {
    Fit f;
    if (kind != ColumnKind::Number) return f;
    if (!wide()) lo.clear();
    if (type == NumberType::Float && bits >= 64) {
        if (wide()) lo.resize(data.size(), 0.0);
        fitComplex();
        return f;
    }
    for (size_t r = 0; r < data.size(); ++r) {
        const Quad was = quad(r);
        if (isnan(was)) continue;
        Quad q = was;
        if (!fitNumber(q, type, bits)) ++f.lost;
        else if (q != was) ++f.changed;
        else continue;
        setQuad(r, q);
    }
    if (wide()) lo.resize(data.size(), 0.0);
    fitComplex();
    return f;
}

void Column::fitComplex() {
    for (size_t r = 0; r < std::min(cx.size(), data.size()); ++r)
        if (markOf(data[r]) == Mark::Complex)
            for (Quad* p : {&cx[r].re, &cx[r].im}) fitNumber(*p, type, bits);
}

Column::Fit Column::setFormat(NumberType t, int newBits) {
    Fit f;
    std::vector<Quad> q(data.size());
    for (size_t r = 0; r < q.size(); ++r) q[r] = quad(r);
    type = t;
    bits = newBits;
    lo.clear();
    for (size_t r = 0; r < q.size(); ++r) {
        const Quad was = q[r];
        if (!fitNumber(q[r], type, bits)) ++f.lost;
        else if (!isnan(was) && q[r] != was) ++f.changed;
        setQuad(r, q[r]);
    }
    fitComplex();
    applyReference();  // the originals lose nothing
    return f;
}

std::string Column::numberText(size_t row, bool full) const {
    const Quad q = quad(row);
    switch (markOf(q)) {
    case Mark::NotANumber: return "NaN";
    case Mark::DivZero: return "DIV/0";
    case Mark::Complex: {
        if (row >= cx.size()) return "NaN";
        const CQuad& z = cx[row];
        std::string im = numberText(z.im, full);
        if (im == "1" || im == "-1") im.pop_back();
        if (z.re.hi == 0) return im + "i";
        return numberText(z.re, full) + (z.im.hi < 0 ? "" : "+") + im + "i";
    }
    default: return numberText(q, full);
    }
}

std::string Column::numberText(const Quad& q, bool full) const {
    if (isnan(q)) return {};
    if (!isfinite(q)) return ascii::formatG(q.hi);
    if (type == NumberType::Integer) return formatQuad(q, 32);
    if (bits > 64) return full ? formatQuad(q) : ascii::formatG(q.hi, 10);
    if (bits == 64 && !full) return ascii::formatG(q.hi, 10);
    // the shortest text that gives the same number back: 0.1, not 0.09997558594
    const int first = bits == 16 ? 3 : bits == 32 ? 6 : 15, last = bits == 16 ? 5 : bits == 32 ? 9 : 17;
    for (int d = first; d < last; ++d) {
        const std::string s = ascii::formatG(q.hi, d);
        Quad back;
        if (parseQuad(s, back) && fitNumber(back, type, bits) && back.hi == q.hi) return s;
    }
    return ascii::formatG(q.hi, last);
}

void Column::setMasked(size_t row, bool on) {
    if (on) masked.insert(row);
    else masked.erase(row);
}

std::vector<double> Column::kept() const {
    std::vector<double> v = data;
    for (size_t r : masked)
        if (r < v.size()) v[r] = kNaN;
    if (filtered)
        for (size_t r = 0; r < std::min(v.size(), filtered->size()); ++r)
            if ((*filtered)[r]) v[r] = kNaN;
    return v;
}

void Column::eraseMaskRow(size_t row) {
    std::set<size_t> now;
    for (size_t r : masked)
        if (r != row) now.insert(r > row ? r - 1 : r);
    masked = std::move(now);
}

void Column::insertMaskRow(size_t row) {
    std::set<size_t> now;
    for (size_t r : masked) now.insert(r >= row ? r + 1 : r);
    masked = std::move(now);
}

void Column::eraseRow(size_t row) {
    eraseMaskRow(row);
    auto cut = [row](auto& v) { if (row < v.size()) v.erase(v.begin() + static_cast<long>(row)); };
    cut(data);
    cut(lo);
    cut(cx);
    cut(text);
    cut(cellFormulas);
    if (reference) cut(reference->original);
}

void Column::insertRow(size_t row) {
    insertMaskRow(row);
    if (kind == ColumnKind::Text) {
        if (row <= text.size()) text.insert(text.begin() + static_cast<long>(row), "");
        return;
    }
    if (row <= lo.size() && !lo.empty()) lo.insert(lo.begin() + static_cast<long>(row), 0.0);
    if (row <= cx.size() && !cx.empty()) cx.insert(cx.begin() + static_cast<long>(row), CQuad());
    if (row <= cellFormulas.size() && !cellFormulas.empty()) cellFormulas.insert(cellFormulas.begin() + static_cast<long>(row), "");
    if (reference && row <= reference->original.size())
        reference->original.insert(reference->original.begin() + static_cast<long>(row), Quad(kNaN));
    if (row <= data.size()) data.insert(data.begin() + static_cast<long>(row), kNaN);
}

void Column::clearCell(size_t row) {
    masked.erase(row);
    if (row < text.size()) text[row].clear();
    if (row < data.size()) data[row] = kNaN;
    if (row < lo.size()) lo[row] = 0.0;
    setCellFormula(row, "");
}

void Column::trim() {
    while (!data.empty() && isEmptyCell(data.back()) && cellFormula(data.size() - 1).empty()) data.pop_back();
    if (cellFormulas.size() > data.size()) cellFormulas.resize(data.size());
    if (cx.size() > data.size()) cx.resize(data.size());
    if (lo.size() > data.size()) lo.resize(data.size());
    while (!text.empty() && text.back().empty()) text.pop_back();
    masked.erase(masked.lower_bound(size()), masked.end());
}

void Column::copyCell(size_t row, const Column& from, size_t fromRow) {
    setQuad(row, from.quad(fromRow));
    setCellFormula(row, from.cellFormula(fromRow));
    if (fromRow < from.cx.size() && markOf(data[row]) == Mark::Complex) {
        cx.resize(std::max(cx.size(), row + 1));
        cx[row] = from.cx[fromRow];
    }
}

void Column::convert(const Unit& from, const Unit& to) {
    if (filter) {  // the same rows as before
        filter->a = convertValue(filter->a, from, to);
        filter->b = convertValue(filter->b, from, to);
        for (double& v : filter->numbers) v = convertValue(v, from, to);
    }
    if (reference) {
        for (Quad& q : reference->original) q = convertQuad(q, from, to);
        reference->factor = to.factor;
    }
    for (CQuad& z : cx) z = {convertQuad(z.re, from, to), z.im * quadFactor(from.factor) / quadFactor(to.factor)};
    if (!wide()) {
        convertValues(data, from, to);
        return;
    }
    for (size_t r = 0; r < data.size(); ++r) setQuad(r, convertQuad(quad(r), from, to));
}

std::string Column::textAt(size_t row) const { return row < text.size() ? text[row] : std::string(); }

void Column::setText(size_t row, const std::string& s) {
    if (row >= text.size()) text.resize(row + 1);
    text[row] = s;
}

// ------------------------------------------------------------- Worksheet

size_t Worksheet::rowCount() const {
    size_t n = 0;
    for (const Column& c : columns) n = std::max(n, c.size());
    return n;
}

std::string Worksheet::nextColumnName() const {
    for (int k = 0;; ++k) {
        std::string s = letters(k);
        bool used = false;
        for (const Column& c : columns) used = used || c.name == s;
        if (constants)
            for (const UserConstant& k : *constants) used = used || k.name == s;
        if (!used) return s;
    }
}

Column& Worksheet::addColumn(ColumnRole role, const std::string& longName, const std::string& unit) {
    Column c;
    c.name = nextColumnName();
    c.role = role;
    c.longName = longName;
    c.unit = unit;
    c.unitAuto = unit.empty();
    columns.push_back(std::move(c));
    return columns.back();
}

Column& Worksheet::insertColumn(int index, ColumnRole role) {
    Column c;
    c.name = nextColumnName();
    c.role = role;
    index = std::clamp(index, 0, static_cast<int>(columns.size()));
    return *columns.insert(columns.begin() + index, std::move(c));
}

int Worksheet::indexOf(uint64_t columnId) const {
    for (size_t i = 0; i < columns.size(); ++i)
        if (columns[i].id == columnId) return static_cast<int>(i);
    return -1;
}

Column* Worksheet::byId(uint64_t columnId) {
    int i = indexOf(columnId);
    return i < 0 ? nullptr : &columns[static_cast<size_t>(i)];
}
const Column* Worksheet::byId(uint64_t columnId) const {
    int i = indexOf(columnId);
    return i < 0 ? nullptr : &columns[static_cast<size_t>(i)];
}

Column* Worksheet::byName(const std::string& n) {
    return const_cast<Column*>(static_cast<const Worksheet*>(this)->byName(n));
}

const Column* Worksheet::byName(const std::string& n) const {
    for (const Column& c : columns)
        if (c.name == n) return &c;
    std::string ln = lower(n);
    for (const Column& c : columns)
        if (!c.longName.empty() && lower(c.longName) == ln) return &c;
    return nullptr;
}

int Worksheet::xFor(int ci) const {
    for (int k = ci - 1; k >= 0; --k)
        if (columns[static_cast<size_t>(k)].role == ColumnRole::X) return k;
    for (size_t k = 0; k < columns.size(); ++k)
        if (columns[k].role == ColumnRole::X) return static_cast<int>(k);
    return -1;
}

// ---------------------------------------------------------------- recalc

namespace {

class SheetContext : public EvalContext {
public:
    SheetContext(Worksheet& ws, size_t rows) : ws_(ws), rows_(rows) {}
    size_t rows() const override { return rows_; }

    bool column(const std::string& name, Value& out) override {
        const Column* c = ws_.byName(name);
        if (!c) return false;
        fill(*c, out);
        return true;
    }
    bool columnAt(int k, Value& out) override {
        if (k < 1 || k > static_cast<int>(ws_.columns.size())) return false;
        fill(ws_.columns[static_cast<size_t>(k - 1)], out);
        return true;
    }

    bool constant(const std::string& name, Value& out) override {
        if (!ws_.constants) return false;
        for (const UserConstant& k : *ws_.constants)
            if (k.name == name) {
                if (!k.error.empty()) throw EvalError("$" + name + ": " + k.error);
                out = Value::number(k.value, k.unit.empty() ? Unit{} : parseUnit(k.unit).unit);
                if (markOf(k.value) == Mark::Complex) out.cx = {k.z};
                else out.lo = {k.lo};
                return true;
            }
        return false;
    }

private:
    Worksheet& ws_;
    size_t rows_;

    void fill(const Column& c, Value& out) {
        if (c.kind == ColumnKind::Text) throw EvalError(loc("la colonna ") + c.name + loc(" contiene testo"));
        out = Value::vector(c.data);
        if (c.wide()) out.lo = c.lo;
        out.cx = c.cx;
        if (!c.unit.empty()) {
            UnitParse up = c.parsedUnit();
            if (up.ok)
                out.unit = up.unit;
            else
                warn(loc("unità di ") + c.name + loc(" non riconosciuta (") + c.unit + loc("): trattata come numero puro"));
        }
    }
};

// The result of a formula in its column, in the unit of the column. Throws EvalError.
template <class T>
void store(Column& c, const BasicValue<T>& v, size_t rows) {
    const size_t n = v.scalar ? std::max<size_t>(rows, 1) : v.v.size();
    std::vector<T> out(n);
    for (size_t r = 0; r < n; ++r) out[r] = v.at(r);
    std::vector<CQuad> cx(v.cx.empty() ? 0 : n);
    for (size_t r = 0; r < cx.size(); ++r)
        if (markOf(out[r]) == Mark::Complex) cx[r] = v.cat(r);
    if (c.unitAuto || c.unit.empty()) {
        c.unitAuto = true;
        c.unit = v.unit.symbol();
    } else {
        UnitParse target = c.parsedUnit();
        if (!target.ok) throw EvalError(loc("Unità della colonna non valida: ") + target.error);
        if (!v.unit.isPlain()) {
            if (!v.unit.compatible(target.unit))
                throw EvalError(loc("Il risultato è in ") + v.unit.pretty() + loc(", non convertibile in ") + target.unit.pretty());
            for (T& x : out) {
                if constexpr (std::is_same_v<T, Quad>) x = convertQuad(x, v.unit, target.unit);
                else x = convertValue(x, v.unit, target.unit);
            }
            for (CQuad& z : cx)
                z = {convertQuad(z.re, v.unit, target.unit), z.im * quadFactor(v.unit.factor) / quadFactor(target.unit.factor)};
        }
    }
    c.cx = std::move(cx);
    if constexpr (std::is_same_v<T, Quad>) {
        c.data.assign(n, kNaN);
        c.lo.clear();
        for (size_t r = 0; r < n; ++r) c.setQuad(r, out[r]);
    } else {
        c.data = std::move(out);
        c.lo.clear();
    }
}

}  // namespace

void Worksheet::recalc() {
    calculateFormulas();
    applyFilters();
}

bool Worksheet::hasFilter() const {
    return std::any_of(columns.begin(), columns.end(), [](const Column& c) { return c.filter.has_value(); });
}

size_t Worksheet::filteredRows() const {
    if (columns.empty() || !columns[0].filtered) return 0;
    return static_cast<size_t>(std::count(columns[0].filtered->begin(), columns[0].filtered->end(), true));
}

void Worksheet::applyFilters() {
    std::shared_ptr<std::vector<bool>> out;
    if (hasFilter()) {
        out = std::make_shared<std::vector<bool>>(rowCount(), false);
        for (const Column& c : columns)
            if (c.filter)
                for (size_t r = 0; r < out->size(); ++r)
                    if (!passes(c, r)) (*out)[r] = true;
    }
    for (Column& c : columns) c.filtered = out;
}

void Worksheet::calculateFormulas() {
    for (Column& c : columns)
        if (c.formula.empty()) {
            c.fit();
            c.syncReference();
        }
    std::vector<int> fcols;
    for (size_t k = 0; k < columns.size(); ++k) {
        columns[k].formulaError.clear();
        columns[k].formulaWarnings.clear();
        if (!columns[k].formula.empty() && columns[k].kind == ColumnKind::Number) fcols.push_back(static_cast<int>(k));
    }
    if (fcols.empty()) return;

    // parse and dependencies
    std::map<int, Expression> exprs;
    std::map<int, std::vector<int>> deps;
    for (int k : fcols) {
        Column& c = columns[static_cast<size_t>(k)];
        std::string err;
        Expression e;
        if (!e.parse(c.formula, err)) {
            c.formulaError = loc("Sintassi: ") + err;
            continue;
        }
        for (const std::string& r : e.references()) {
            int idx = -1;
            if (!r.empty() && r[0] == '#') {
                idx = std::stoi(r.substr(1)) - 1;
                if (idx >= static_cast<int>(columns.size())) idx = -1;
            } else if (const Column* rc = byName(!r.empty() && r[0] == '@' ? r.substr(1) : r)) {
                idx = indexOf(rc->id);
            }
            if (idx >= 0) deps[k].push_back(idx);
        }
        exprs.emplace(k, std::move(e));
    }

    // topological order (DFS); cycles are reported
    std::map<int, int> state;  // 0 new, 1 visiting, 2 done
    std::vector<int> order;
    std::function<bool(int)> visit = [&](int k) -> bool {
        if (state[k] == 2) return true;
        if (state[k] == 1) return false;
        state[k] = 1;
        bool ok = true;
        for (int d : deps[k])
            if (exprs.count(d) && !visit(d)) ok = false;
        state[k] = 2;
        if (ok) order.push_back(k);
        else columns[static_cast<size_t>(k)].formulaError = loc("Riferimento circolare tra colonne");
        return ok;
    };
    for (auto& [k, e] : exprs) visit(k);

    size_t rows = 0;
    for (const Column& c : columns)
        if (c.formula.empty()) rows = std::max(rows, c.size());

    // Formulas such as seq() make rows of their own. Those that fill the rows
    // there are (i, rnd(), a single number) wait for them: last = true.
    // Gives false for a formula that has to wait.
    auto calculate = [&](int k, bool last) {
        Column& c = columns[static_cast<size_t>(k)];
        if (!c.formulaError.empty()) return true;
        if (!last && exprs.at(k).usesRows()) return false;
        SheetContext ctx(*this, rows);
        ctx.rng.seed(20261221ULL ^ (c.id * 0x9E3779B97F4A7C15ULL));  // each column its own numbers, always the same
        try {
            // 128-bit arithmetic when the result or one of the columns needs it
            bool wide = c.wide();
            for (int d : deps[k]) wide = wide || columns[static_cast<size_t>(d)].wide();
            if (wide) {
                const QuadValue v = exprs.at(k).evaluateQuad(ctx);
                if (v.scalar && !last) return false;
                store(c, v, rows);
            } else {
                const Value v = exprs.at(k).evaluate(ctx);
                if (v.scalar && !last) return false;
                store(c, v, rows);
            }
            rows = std::max(rows, c.data.size());
            c.formulaWarnings = ctx.warnings;
            c.takeOriginals();
            c.applyReference();
            if (const size_t lost = c.fit().lost)
                c.formulaWarnings.push_back(std::to_string(lost) + loc(" valori fuori dall'intervallo di ") +
                                            formatName(c.type, c.bits) + loc(": celle vuote"));
        } catch (const EvalError& e) {
            c.formulaError = e.what();
        }
        return true;
    };
    std::set<int> pending(order.begin(), order.end()), waiting;
    auto ready = [&](int k) {
        return std::none_of(deps[k].begin(), deps[k].end(), [&](int d) { return pending.count(d) > 0; });
    };
    while (!pending.empty()) {
        bool moved = false;
        for (int k : order) {
            if (!pending.count(k) || waiting.count(k) || !ready(k)) continue;
            if (calculate(k, false)) pending.erase(k);
            else waiting.insert(k);
            moved = true;
        }
        if (moved) continue;
        const auto next = std::find_if(order.begin(), order.end(), [&](int k) { return pending.count(k) && ready(k); });
        if (next == order.end()) break;
        calculate(*next, true);
        pending.erase(*next);
    }
}

namespace {
void fail(UserConstant& k, int column, const std::string& why) {
    if (!k.error.empty()) return;
    k.error = why;
    k.badColumn = column;
}

// Calculates the constants given by a formula, each after those it uses.
class ConstantSolver : public EvalContext {
public:
    explicit ConstantSolver(ConstantTable& t) : t_(t), state_(t.size(), 0) {}

    void solve(size_t r) {
        UserConstant& k = t_[r];
        if (state_[r] == 2 || k.formula.empty()) return;
        if (state_[r] == 1) throw EvalError(loc("riferimento circolare tra costanti"));
        state_[r] = 1;
        try {
            Expression e;
            std::string msg;
            if (!e.parse(k.formula, msg)) throw EvalError(msg);
            QuadValue v = e.evaluateQuad(*this);
            if (!v.scalar || v.v.size() != 1) throw EvalError(loc("il risultato deve essere un numero solo"));
            const bool cplx = markOf(v.v[0]) == Mark::Complex;
            if (!cplx && !isfinite(v.v[0])) throw EvalError(loc("il risultato non è un numero"));
            CQuad z = cplx ? v.cat(0) : CQuad(v.v[0]);
            if (k.unit.empty()) {
                k.unit = v.unit.symbol();
                k.unitAuto = !k.unit.empty();
            } else if (const UnitParse want = parseUnit(k.unit); want.ok && !v.unit.isPlain()) {
                if (!v.unit.compatible(want.unit))
                    fail(k, 2, loc("Il risultato è in ") + v.unit.pretty() + loc(", non convertibile in ") + want.unit.pretty());
                else
                    z = {convertQuad(z.re, v.unit, want.unit), z.im * quadFactor(v.unit.factor) / quadFactor(want.unit.factor)};
            }
            k.z = z;
            k.value = cplx ? marked(Mark::Complex) : z.re.hi;
            k.lo = cplx ? 0.0 : z.re.lo;
        } catch (const EvalError& e) {
            fail(k, 1, e.what());
        }
        state_[r] = 2;
    }

    bool constant(const std::string& name, Value& out) override {
        for (size_t r = 0; r < t_.size(); ++r) {
            UserConstant& k = t_[r];
            if (k.name != name) continue;
            solve(r);
            if (!k.error.empty()) throw EvalError("$" + name + ": " + k.error);
            out = Value::number(k.value, k.unit.empty() ? Unit{} : parseUnit(k.unit).unit);
            if (markOf(k.value) == Mark::Complex) out.cx = {k.z};
            else out.lo = {k.lo};
            return true;
        }
        return false;
    }

private:
    ConstantTable& t_;
    std::vector<int> state_;  // 0 new, 1 in progress, 2 done
};
}  // namespace

int followColumnNames(const Worksheet& before, Worksheet& after) {
    bool renamed = false;
    for (const Column& c : after.columns) {
        const Column* old = before.byId(c.id);
        renamed = renamed || !old || old->name != c.name || old->longName != c.longName;
    }
    if (!renamed) return 0;
    auto identifier = [](const std::string& s) {
        bool ok = !s.empty() && !ascii::isDigit(static_cast<unsigned char>(s[0])) && s != "i";
        for (unsigned char c : s) ok = ok && (ascii::isAlnum(c) || c == '_' || c >= 0x80);
        return ok;
    };
    int count = 0;
    for (Column& c : after.columns) {
        if (c.formula.empty()) continue;
        const Column* self = before.byId(c.id);
        const bool typedNow = !self || self->formula != c.formula;  // may already use the new names
        const std::string f = rewriteNames(c.formula, [&](const std::string& name, NameUse use) -> std::string {
            const Column *was = before.byName(name), *is = after.byName(name);
            if (!was || (is && (typedNow || is->id == was->id))) return name;
            const Column* now = after.byId(was->id);
            if (!now) return name;  // deleted
            const std::string& l = now->longName;
            const bool byLong = was->name != name && after.byName(l) == now &&
                                (use == NameUse::Text ? l.find_first_of("\"'") == std::string::npos
                                                      : identifier(l) && !(use == NameUse::Cell && isFunctionName(l)));
            return byLong ? l : now->name;
        });
        if (f == c.formula) continue;
        c.formula = f;
        ++count;
    }
    return count;
}

std::string followConstantNames(const std::string& formula, const std::map<std::string, std::string>& names) {
    if (formula.find('$') == std::string::npos) return formula;
    return rewriteNames(formula, [&](const std::string& name, NameUse) -> std::string {
        if (name[0] != '$') return name;
        const auto it = names.find(name.substr(1));
        return it == names.end() ? name : "$" + it->second;
    });
}

ConstantTable readConstants(Worksheet& w, const std::set<std::string>& columnNames) {
    ConstantTable t;
    if (w.columns.size() < 3) return t;
    auto word = [](unsigned char c, bool first) {
        return ascii::isAlpha(c) || c == '_' || c >= 0x80 || (!first && ascii::isDigit(c));
    };
    for (size_t r = 0; r < w.rowCount(); ++r) {
        UserConstant k;
        k.name = w.columns[0].textAt(r);
        k.formula = w.columns[1].cellFormula(r);
        k.value = k.formula.empty() ? w.columns[1].value(r) : kNaN;
        k.lo = quadFromDecimal(k.value).lo;  // the decimal number typed
        if (r < w.columns[1].cx.size()) k.z = w.columns[1].cx[r];
        k.unit = w.columns[2].textAt(r);
        auto bad = [&k](int column, const std::string& why) { fail(k, column, why); };
        if (k.name.empty()) {
            if (!std::isnan(k.value) || !k.unit.empty() || !k.formula.empty()) bad(0, loc("manca il nome"));
        } else {
            bool ok = true;
            for (size_t i = 0; i < k.name.size(); ++i) ok = ok && word(static_cast<unsigned char>(k.name[i]), i == 0);
            if (!ok) bad(0, loc("il nome può avere solo lettere, cifre e _, e non inizia con una cifra"));
            auto taken = [&](const std::string& why) {
                if (k.error.empty()) k.conflict = true;
                bad(0, why);
            };
            if (columnNames.count(k.name)) taken(loc("è già il nome breve di una colonna"));
            bool known = k.name == "i";
            for (const ConstantInfo& c : constantList()) known = known || k.name == c.name;
            if (known) taken( loc("è già il nome di una costante fondamentale o del numero di riga"));
            for (const UserConstant& o : t)
                if (o.name == k.name) taken(loc("il nome è già usato in un'altra riga"));
            if (k.formula.empty() && std::isnan(k.value) && markOf(k.value) != Mark::Complex) bad(1, loc("manca il valore"));
            if (!k.unit.empty())
                if (UnitParse up = parseUnit(k.unit); !up.ok) bad(2, loc("unità non riconosciuta: ") + up.error);
        }
        t.push_back(k);
    }
    // a name used twice cannot be trusted from either row
    for (UserConstant& a : t)
        for (const UserConstant& b : t)
            if (&a != &b && !a.name.empty() && a.name == b.name && a.error.empty()) {
                a.error = loc("il nome è già usato in un'altra riga");
                a.badColumn = 0;
            }
    // There are no columns here: a bare N is the constant N. It gets its $, so
    // that it is written as in the sheets and follows a change of name.
    std::set<std::string> names;
    for (const UserConstant& k : t) names.insert(k.name);
    names.erase("");
    for (const ConstantInfo& c : constantList()) names.erase(c.name);
    Column& values = w.columns[1];
    for (size_t r = 0; r < t.size(); ++r) {
        if (t[r].formula.empty()) continue;
        const std::string f = rewriteNames(t[r].formula, [&](const std::string& name, NameUse use) {
            return use == NameUse::Bare && names.count(name) ? "$" + name : name;
        });
        if (f == t[r].formula) continue;
        t[r].formula = f;
        values.setCellFormula(r, f);
    }
    ConstantSolver solver(t);
    for (size_t r = 0; r < t.size(); ++r) {
        UserConstant& k = t[r];
        if (!k.formula.empty()) {
            solver.solve(r);
            if (!k.error.empty()) values.setQuad(r, kNaN);
            else values.setComplex(r, k.z);
        }
        k.text = values.numberText(r, false);
    }
    return t;
}

}  // namespace sing
