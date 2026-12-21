#include "core/worksheet.h"
#include "core/i18n.h"
#include "core/ascii.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>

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

// ---------------------------------------------------------------- Column

std::string Column::axisLabel() const {
    std::string n = displayName();
    UnitParse up = parsedUnit();
    std::string u = up.ok ? up.unit.pretty() : unit;
    return u.empty() ? n : n + " (" + u + ")";
}

double Column::value(size_t row) const { return row < data.size() ? data[row] : kNaN; }

void Column::setValue(size_t row, double v) {
    if (row >= data.size()) data.resize(row + 1, kNaN);
    data[row] = v;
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
        if (std::none_of(columns.begin(), columns.end(), [&](const Column& c) { return c.name == s; })) return s;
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

private:
    Worksheet& ws_;
    size_t rows_;

    void fill(const Column& c, Value& out) {
        if (c.kind == ColumnKind::Text) throw EvalError(loc("la colonna ") + c.name + loc(" contiene testo"));
        out = Value::vector(c.data);
        if (!c.unit.empty()) {
            UnitParse up = c.parsedUnit();
            if (up.ok)
                out.unit = up.unit;
            else
                warn(loc("unità di ") + c.name + loc(" non riconosciuta (") + c.unit + loc("): trattata come numero puro"));
        }
    }
};

}  // namespace

void Worksheet::recalc() {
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
            } else if (const Column* rc = byName(r)) {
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

    for (int k : order) {
        Column& c = columns[static_cast<size_t>(k)];
        if (!c.formulaError.empty()) continue;
        SheetContext ctx(*this, rows);
        try {
            Value v = exprs.at(k).evaluate(ctx);
            size_t n = v.scalar ? std::max<size_t>(rows, 1) : v.v.size();
            std::vector<double> out(n);
            for (size_t r = 0; r < n; ++r) out[r] = v.at(r);
            if (c.unitAuto || c.unit.empty()) {
                c.unitAuto = true;
                c.unit = v.unit.symbol();
            } else {
                UnitParse target = c.parsedUnit();
                if (!target.ok) {
                    c.formulaError = loc("Unità della colonna non valida: ") + target.error;
                    continue;
                }
                if (!v.unit.isPlain()) {
                    if (!v.unit.compatible(target.unit)) {
                        c.formulaError = loc("Il risultato è in ") + v.unit.pretty() + loc(", non convertibile in ") +
                                         target.unit.pretty();
                        continue;
                    }
                    for (double& x : out) x = convertValue(x, v.unit, target.unit);
                }
            }
            c.data = std::move(out);
            c.formulaWarnings = ctx.warnings;
        } catch (const EvalError& e) {
            c.formulaError = e.what();
        }
    }
}

}  // namespace sing
