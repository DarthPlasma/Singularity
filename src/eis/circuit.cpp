#include "eis/circuit.h"
#include "core/i18n.h"
#include "core/ascii.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>

namespace sing::eis {

namespace {

const cd J(0.0, 1.0);

// tanh that stays finite for large real parts
cd ctanh(cd z) {
    if (std::fabs(z.real()) > 20.0) return cd(z.real() > 0 ? 1.0 : -1.0, 0.0);
    return std::tanh(z);
}

cd zR(const double* p, double) { return cd(p[0], 0.0); }
cd zC(const double* p, double w) { return 1.0 / (J * w * p[0]); }
cd zL(const double* p, double w) { return J * w * p[0]; }
cd zCPE(const double* p, double w) { return 1.0 / (p[0] * std::pow(J * w, p[1])); }
cd zW(const double* p, double w) { return p[0] * cd(1.0, -1.0) / std::sqrt(w); }
cd zWo(const double* p, double w) {
    cd s = std::sqrt(J * w * p[1]);
    return p[0] / (s * ctanh(s));
}
cd zWs(const double* p, double w) {
    cd s = std::sqrt(J * w * p[1]);
    return p[0] * ctanh(s) / s;
}
cd zG(const double* p, double w) { return p[0] / std::sqrt(1.0 + J * w * p[1]); }

// i18n: begin (texts translated where shown)
const std::vector<ElementType> kTypes = {
    {"R", "Resistenza", {""}, {"Ω"}, {100.0}, {{1e-6, 1e12}}, zR},
    {"C", "Condensatore", {""}, {"F"}, {1e-6}, {{1e-15, 1e3}}, zC},
    {"L", "Induttanza", {""}, {"H"}, {1e-6}, {{1e-15, 1e3}}, zL},
    {"CPE", "Constant Phase Element", {"Q", "n"}, {"S·s^n", "-"}, {1e-5, 0.9}, {{1e-15, 1e3}, {0.01, 1.0}}, zCPE},
    {"Q", "Constant Phase Element (alias)", {"Q", "n"}, {"S·s^n", "-"}, {1e-5, 0.9}, {{1e-15, 1e3}, {0.01, 1.0}}, zCPE},
    {"W", "Warburg semi-infinito", {""}, {"Ω·s^-1/2"}, {100.0}, {{1e-6, 1e12}}, zW},
    {"Wo", "Warburg finito (open)", {"R", "T"}, {"Ω", "s"}, {100.0, 1.0}, {{1e-6, 1e12}, {1e-9, 1e6}}, zWo},
    {"Ws", "Warburg finito (short)", {"R", "T"}, {"Ω", "s"}, {100.0, 1.0}, {{1e-6, 1e12}, {1e-9, 1e6}}, zWs},
    {"G", "Gerischer", {"R", "t"}, {"Ω", "s"}, {100.0, 1e-3}, {{1e-6, 1e12}, {1e-12, 1e6}}, zG},
};
// i18n: end

struct Tok {
    enum K { Par, El, Dash, Comma, Close, End } k;
    std::string text;
};

std::vector<Tok> tokenize(const std::string& s) {
    std::vector<Tok> out;
    size_t i = 0;
    auto skip = [&] { while (i < s.size() && sing::ascii::isSpace(static_cast<unsigned char>(s[i]))) ++i; };
    skip();
    while (i < s.size()) {
        char c = s[i];
        if (c == 'p') {
            size_t j = i + 1;
            while (j < s.size() && sing::ascii::isSpace(static_cast<unsigned char>(s[j]))) ++j;
            if (j < s.size() && s[j] == '(') {
                out.push_back({Tok::Par, ""});
                i = j + 1;
                skip();
                continue;
            }
        }
        if (sing::ascii::isAlpha(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < s.size() && (sing::ascii::isAlnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
            out.push_back({Tok::El, s.substr(i, j - i)});
            i = j;
        } else if (c == '-') { out.push_back({Tok::Dash, ""}); ++i; }
        else if (c == ',') { out.push_back({Tok::Comma, ""}); ++i; }
        else if (c == ')') { out.push_back({Tok::Close, ""}); ++i; }
        else throw CircuitError(loc("Carattere non valido in posizione ") + std::to_string(i + 1) + ": '" + s.substr(i) + "'");
        skip();
    }
    out.push_back({Tok::End, ""});
    return out;
}

class Builder {
public:
    Builder(const std::vector<Tok>& t, std::vector<Parameter>& params) : t_(t), params_(params) {}

    std::unique_ptr<Node> series() {
        std::vector<std::unique_ptr<Node>> kids;
        kids.push_back(term());
        while (t_[p_].k == Tok::Dash) {
            ++p_;
            kids.push_back(term());
        }
        if (kids.size() == 1) return std::move(kids[0]);
        auto n = std::make_unique<Node>();
        n->kind = Node::Series;
        n->children = std::move(kids);
        return n;
    }
    bool atEnd() const { return t_[p_].k == Tok::End; }

private:
    const std::vector<Tok>& t_;
    std::vector<Parameter>& params_;
    std::vector<std::string> names_;
    size_t p_ = 0;

    std::unique_ptr<Node> term() {
        const Tok& t = t_[p_++];
        if (t.k == Tok::Par) {
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(series());
            while (t_[p_].k == Tok::Comma) {
                ++p_;
                kids.push_back(series());
            }
            if (t_[p_++].k != Tok::Close) throw CircuitError(loc("Parentesi non chiusa in p(...)"));
            if (kids.size() < 2) throw CircuitError(loc("p(...) richiede almeno due rami separati da ','"));
            auto n = std::make_unique<Node>();
            n->kind = Node::Parallel;
            n->children = std::move(kids);
            return n;
        }
        if (t.k == Tok::El) return element(t.text);
        throw CircuitError(loc("Sintassi non valida: atteso un elemento o p(...)"));
    }

    std::unique_ptr<Node> element(const std::string& name) {
        if (std::find(names_.begin(), names_.end(), name) != names_.end())
            throw CircuitError(loc("Nome elemento duplicato: '") + name + "'");
        const ElementType* et = elementTypeFor(name);
        if (!et) {
            std::string valid;
            for (const auto& e : kTypes) valid += (valid.empty() ? "" : ", ") + e.prefix;
            throw CircuitError(loc("Elemento sconosciuto: '") + name + loc("'. Tipi validi: ") + valid);
        }
        names_.push_back(name);
        auto n = std::make_unique<Node>();
        n->kind = Node::Element;
        n->name = name;
        n->type = et;
        for (size_t k = 0; k < et->params.size(); ++k) {
            Parameter p;
            p.name = et->params[k].empty() ? name : name + "_" + et->params[k];
            p.value = et->defaults[k];
            p.lower = et->bounds[k].first;
            p.upper = et->bounds[k].second;
            p.unit = et->units[k];
            n->paramIndex.push_back(static_cast<int>(params_.size()));
            params_.push_back(p);
        }
        return n;
    }
};

cd nodeZ(const Node& n, const std::vector<double>& v, double w) {
    switch (n.kind) {
    case Node::Element: {
        double p[4];
        for (size_t k = 0; k < n.paramIndex.size(); ++k) p[k] = v[static_cast<size_t>(n.paramIndex[k])];
        return n.type->z(p, w);
    }
    case Node::Series: {
        cd s = 0;
        for (const auto& c : n.children) s += nodeZ(*c, v, w);
        return s;
    }
    case Node::Parallel: {
        cd s = 0;
        for (const auto& c : n.children) s += 1.0 / nodeZ(*c, v, w);
        return 1.0 / s;
    }
    }
    return 0;
}

std::unique_ptr<Node> cloneNode(const Node& n) {
    auto c = std::make_unique<Node>();
    c->kind = n.kind;
    c->name = n.name;
    c->type = n.type;
    c->paramIndex = n.paramIndex;
    for (const auto& k : n.children) c->children.push_back(cloneNode(*k));
    return c;
}

void collectNames(const Node& n, std::vector<std::string>& out) {
    if (n.kind == Node::Element) out.push_back(n.name);
    for (const auto& c : n.children) collectNames(*c, out);
}

}  // namespace

const std::vector<ElementType>& elementTypes() { return kTypes; }

const ElementType* elementTypeFor(const std::string& name) {
    const ElementType* best = nullptr;
    for (const auto& e : kTypes)
        if (name.rfind(e.prefix, 0) == 0 && (!best || e.prefix.size() > best->prefix.size())) best = &e;
    return best;
}

std::string Node::toString() const {
    if (kind == Element) return name;
    std::string out;
    for (size_t i = 0; i < children.size(); ++i) {
        if (i) out += kind == Series ? "-" : ",";
        out += children[i]->toString();
    }
    return kind == Series ? out : "p(" + out + ")";
}

Circuit::Circuit(const std::string& text) {
    std::string t = text;
    while (!t.empty() && sing::ascii::isSpace(static_cast<unsigned char>(t.back()))) t.pop_back();
    while (!t.empty() && sing::ascii::isSpace(static_cast<unsigned char>(t.front()))) t.erase(t.begin());
    if (t.empty()) throw CircuitError(loc("Stringa di circuito vuota"));
    std::vector<Tok> toks = tokenize(t);
    Builder b(toks, parameters);
    root_ = b.series();
    if (!b.atEnd()) throw CircuitError(loc("Sintassi non valida: simboli inattesi alla fine"));
    text_ = root_->toString();
}

Circuit::Circuit(const Circuit& o) : parameters(o.parameters), text_(o.text_), root_(cloneNode(*o.root_)) {}

Circuit& Circuit::operator=(const Circuit& o) {
    if (this != &o) {
        parameters = o.parameters;
        text_ = o.text_;
        root_ = cloneNode(*o.root_);
    }
    return *this;
}

std::vector<std::string> Circuit::paramNames() const {
    std::vector<std::string> out;
    for (const auto& p : parameters) out.push_back(p.name);
    return out;
}

std::vector<std::string> Circuit::elementNames() const {
    std::vector<std::string> out;
    collectNames(*root_, out);
    return out;
}

cd Circuit::impedance(double freq, const std::vector<double>& values) const {
    return nodeZ(*root_, values, 2.0 * std::numbers::pi * freq);
}

std::vector<cd> Circuit::impedance(const std::vector<double>& freq, const std::vector<double>& values) const {
    std::vector<cd> z(freq.size());
    for (size_t i = 0; i < freq.size(); ++i) z[i] = impedance(freq[i], values);
    return z;
}

std::vector<cd> Circuit::impedance(const std::vector<double>& freq) const {
    std::vector<double> v;
    for (const auto& p : parameters) v.push_back(p.value);
    return impedance(freq, v);
}

const std::vector<Preset>& presets() {
    // i18n: begin (texts translated where shown)
    static const std::vector<Preset> k = {
        {"Randles semplice", "R0-p(R1,C1)"},
        {"Randles con CPE", "R0-p(R1,CPE1)"},
        {"Randles con Warburg", "R0-p(R1-W1,C1)"},
        {"Randles CPE + Warburg", "R0-p(R1-W1,CPE1)"},
        {"Randles CPE + Warburg finito (open)", "R0-p(R1-Wo1,CPE1)"},
        {"Due costanti di tempo", "R0-p(R1,CPE1)-p(R2,CPE2)"},
        {"Rivestimento (coating)", "R0-p(CPE1,R1-p(CPE2,R2))"},
        {"Induttanza + Randles", "L0-R0-p(R1,CPE1)"},
    };
    // i18n: end
    return k;
}

}  // namespace sing::eis
