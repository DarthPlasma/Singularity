// Core checks. Reference numbers come from the Python tools (IMPeDANCE,
// voltammetria_integrazione.py, scipy) on the same data.
#include <algorithm>
#include <chrono>
#include <functional>
#include <random>
#include <set>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "chrom/chrom.h"
#include "peaks/peaks.h"
#include "core/elements.h"
#include "core/expr.h"
#include "core/extrema.h"
#include "core/field.h"
#include "core/space.h"
#include "core/richtext.h"
#include "core/spline.h"
#include "core/textio.h"
#include "core/units.h"
#include "core/cells.h"
#include "core/zip.h"
#include <fstream>
#include <iterator>
#include "core/tables.h"
#include "core/worksheet.h"
#include "eis/eisfit.h"
#include "stats/stats.h"
#include "stats/tests.h"
#include "dsp/dsp.h"
#include "volt/volt.h"

using namespace sing;

static int gFail = 0, gPass = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) ++gPass;                                                       \
        else { ++gFail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static bool near(double a, double b, double rel, double abs_ = 0) {
    return std::fabs(a - b) <= std::max(abs_, rel * std::fabs(b));
}
#define NEAR(a, b, rel)                                                                          \
    do {                                                                                         \
        double _a = (a), _b = (b);                                                               \
        if (near(_a, _b, rel, 1e-300)) ++gPass;                                                  \
        else { ++gFail; std::printf("FAIL %s:%d  %s = %.10g, atteso %.10g\n", __FILE__, __LINE__, #a, _a, _b); } \
    } while (0)
#define EQ(a, b)                                                                                  \
    do {                                                                                          \
        std::string _a = (a), _b = (b);                                                           \
        if (_a == _b) ++gPass;                                                                    \
        else { ++gFail; std::printf("FAIL %s:%d  %s = \"%s\", atteso \"%s\"\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } \
    } while (0)

static Unit U(const char* s) {
    UnitParse p = parseUnit(s);
    if (!p.ok) std::printf("  (unità '%s' non valida: %s)\n", s, p.error.c_str());
    return p.unit;
}

static void testUnits() {
    NEAR(U("mV").factor, 1e-3, 1e-12);
    NEAR(U("kΩ").factor, 1e3, 1e-12);
    NEAR(U("kOhm").factor, 1e3, 1e-12);
    EQ(U("kOhm").symbol(), "kΩ");
    NEAR(U("uA").factor, 1e-6, 1e-12);
    EQ(U("uA").symbol(), "µA");
    NEAR(U("mM").factor, 1.0, 1e-12);       // millimolar = mol/m^3
    CHECK(U("mM").dim == U("mol/m^3").dim);
    NEAR(U("cm^-2").factor, 1e4, 1e-12);
    NEAR(U("cm2").factor, 1e-4, 1e-12);
    NEAR(U("cm²").factor, 1e-4, 1e-12);
    CHECK(U("J/(mol·K)").dim == U("J/mol/K").dim);
    CHECK(U("V/s").compatible(U("mV/s")));
    NEAR(convertValue(100, U("mV/s"), U("V/s")), 0.1, 1e-12);
    NEAR(convertValue(25, U("°C"), U("K")), 298.15, 1e-12);
    NEAR(convertValue(1, U("mAh"), U("C")), 3.6, 1e-12);
    NEAR(convertValue(1, U("h"), U("min")), 60, 1e-12);
    CHECK(U("Ω·s^-1/2").dim == U("Ohm/s^0.5").dim);
    CHECK(parseUnit("S·s^n").ok == false);
    CHECK(parseUnit("V s").ok);
    EQ(U("A·h").symbol(), "A·h");  // typed units stay as written
    EQ(U("V·A").symbol(), "V·A");
    CHECK(U("A·h").dim == U("Ah").dim && std::fabs(U("A·h").factor - U("Ah").factor) < 1e-12);
    EQ((U("mA") * U("h")).symbol(), "mAh");
    EQ((U("µA") * U("s")).symbol(), "µC");
    EQ((U("A") * U("ks")).symbol(), "kC");
    EQ((U("V") * U("s")).symbol(), "Wb");
    EQ((U("V") * U("A")).symbol(), "W");
    EQ((U("mA") * U("V")).symbol(), "mW");
    EQ((U("mAh") * U("V")).symbol(), "mWh");
    EQ((U("mA") * U("V") * U("h")).symbol(), "mWh");
    EQ((U("Ω") * U("F")).symbol(), "s");
    EQ((U("mA") * U("h") / U("g")).symbol(), "mAh/g");
    // ratios
    EQ((U("C") / U("V")).symbol(), "F");
    EQ((U("µC") / U("mV")).symbol(), "mF");
    EQ((U("mC") / U("V") / U("cm^2")).symbol(), "mF/cm^2");
    EQ((U("mC/cm^2") / U("V")).symbol(), "mF/cm^2");
    EQ((U("µA") / U("mV/s")).symbol(), "mF");
    EQ((U("mA") * U("s") / U("V") / U("g")).symbol(), "mF/g");
    EQ((U("mV") / U("µA")).symbol(), "kΩ");
    EQ((U("V") / U("mA/cm^2")).symbol(), "kΩ·cm^2");
    EQ((U("mA") / U("V")).symbol(), "mS");
    EQ((U("mC") / U("s")).symbol(), "mA");
    EQ((U("J") / U("C")).symbol(), "V");
    EQ((U("mWh") / U("mAh")).symbol(), "V");
    EQ((U("mAh") / U("mA")).symbol(), "h");
    EQ((U("mA").pow(2) * U("Ω")).symbol(), "µW");
    EQ((U("Ω") * U("mA").pow(2)).symbol(), "µW");
    EQ((U("V").pow(2) / U("Ω")).symbol(), "W");
    EQ((U("F") * U("V").pow(2)).symbol(), "J");
    EQ((U("J/(mol·K)") * U("K") / U("C/mol")).symbol(), "V");
    EQ((U("mAh") / U("V")).symbol(), "mAh/V");  // 3.6 F: no prefix can say it
    EQ((U("mV") / U("s")).symbol(), "mV/s");
    EQ((U("V") / U("cm")).symbol(), "V/cm");
    EQ((U("C") / U("mol")).symbol(), "C/mol");
    EQ(U("C/V").symbol(), "C/V");  // typed
    // newton, henry, weber, stokes
    EQ((U("kg") * U("m") / U("s^2")).symbol(), "N");
    EQ((U("kg") * U("m/s^2")).symbol(), "N");
    EQ((U("kg") * U("m") / U("s") / U("ms")).symbol(), "kg·m/(s·ms)");
    EQ((U("J") / U("m")).symbol(), "N");
    EQ((U("mJ") / U("mm")).symbol(), "N");
    EQ((U("J") / U("cm")).symbol(), "J/cm");
    EQ((U("N") / U("m^2")).symbol(), "Pa");
    EQ((U("N") / U("mm^2")).symbol(), "MPa");
    EQ((U("N") * U("m")).symbol(), "N·m");  // may be a torque
    EQ((U("V") * U("s") / U("A")).symbol(), "H");
    EQ((U("mV") / U("A/s")).symbol(), "mH");
    EQ((U("mWb") / U("A")).symbol(), "mH");
    EQ((U("Ω") * U("s")).symbol(), "H");
    EQ((U("H") * U("mA")).symbol(), "mWb");
    EQ((U("H") * U("A").pow(2)).symbol(), "J");
    EQ((U("H") / U("Ω")).symbol(), "s");
    EQ((U("Wb") / U("m^2")).symbol(), "T");
    EQ((U("mWb") / U("s")).symbol(), "mV");
    EQ(U("Henry").symbol(), "H");
    EQ(U("webers").symbol(), "Wb");
    EQ(U("cst").symbol(), "cSt");
    EQ(U("cSt").symbol(), "cSt");
    NEAR(convertValue(1, U("cSt"), U("mm^2/s")), 1, 1e-12);
    NEAR(convertValue(1, U("St"), U("cm^2/s")), 1, 1e-12);
    EQ((U("cm").pow(2) / U("s")).symbol(), "cm^2/s");  // a diffusivity stays one
    // hertz
    EQ((U("") / U("s")).symbol(), "Hz");
    EQ((U("") / U("ms")).symbol(), "kHz");
    EQ((U("") / U("h")).symbol(), "h^-1");
    EQ((U("") / U("kHz")).symbol(), "ms");
    EQ((U("V") / U("V") / U("s")).symbol(), "Hz");
    EQ((U("mV") * U("Hz")).symbol(), "mV/s");
    EQ((U("C") * U("Hz")).symbol(), "A");
    EQ((U("Hz") * U("s")).symbol(), "");
    EQ((U("V").pow(2) / U("Hz")).symbol(), "V^2/Hz");
    EQ((U("mV") / U("s")).symbol(), "mV/s");
    EQ(U("s^-1").symbol(), "s^-1");  // typed
    EQ(U("hz").symbol(), "Hz");
    // whatever the name, the size is the same
    for (const char* x : {"mA", "V", "µC", "kΩ", "mF", "s", "h", "mAh", "Wh", "J", "mW", "S", "Wb", "H", "mN", "cSt", "kg", "mm", "kHz"})
        for (const char* y : {"mA", "mV", "C", "Ω", "µF", "s", "h", "Ah", "mWh", "kJ", "W", "mS", "Wb", "mH", "N", "m", "cm", "Hz"})
            for (const Unit& u : {U(x) * U(y), U(x) / U(y), U(x).pow(2) * U(y), U(x).pow(2) / U(y), U(x) * U("A") / U(y)}) {
                const Unit v = U(u.symbol().c_str());
                CHECK(v.dim == u.dim && std::fabs(v.factor / u.factor - 1) < 1e-9);
            }
    EQ(U("mV/s").pretty(), "mV/s");
    EQ(U("cm^-2").pretty(), "cm⁻²");
    EQ(quantityName(U("mV").dim), "Potenziale elettrico");
    EQ(formatWithPrefix(1.2e-6, "C"), "1.2 µC");
}

struct MapCtx : EvalContext {
    Worksheet ws;
    size_t rows() const override { return ws.rowCount(); }
    bool column(const std::string& n, Value& out) override {
        const Column* c = ws.byName(n);
        if (!c) return false;
        out = Value::vector(c->data, parseUnit(c->unit).unit);
        return true;
    }
};

static Value ev(MapCtx& ctx, const std::string& f) {
    Expression e;
    std::string err;
    if (!e.parse(f, err)) {
        std::printf("  parse '%s': %s\n", f.c_str(), err.c_str());
        return {};
    }
    return e.evaluate(ctx);
}

static void testExpressions() {
    MapCtx ctx;
    Column& a = ctx.ws.addColumn(ColumnRole::X, "Tempo", "h");
    a.data = {0, 1, 2, 3};
    Column& b = ctx.ws.addColumn(ColumnRole::Y, "Corrente", "mA");
    b.data = {2, 2, 2, 2};
    Column& c = ctx.ws.addColumn(ColumnRole::Y, "E", "mV");
    c.data = {100, 200, 300, 400};

    Value v = ev(ctx, "A*B");
    EQ(v.unit.symbol(), "mAh");
    NEAR(v.at(3), 6, 1e-12);
    v = ev(ctx, "trapz(B, A)");
    EQ(v.unit.symbol(), "mAh");
    NEAR(v.at(0), 6, 1e-12);
    v = ev(ctx, "integ(col(\"Corrente\"), Tempo)");
    NEAR(v.at(2), 4, 1e-12);
    v = ev(ctx, "C / 1[V]");  // mV/V folds to a plain number
    CHECK(v.unit.isPlain());
    NEAR(v.at(0), 0.1, 1e-12);
    v = ev(ctx, "C + 1[V]");
    EQ(v.unit.symbol(), "mV");
    NEAR(v.at(0), 1100, 1e-12);
    v = ev(ctx, "C + 5");  // plain number adapts
    NEAR(v.at(0), 105, 1e-12);
    bool threw = false;
    try { ev(ctx, "B + C"); } catch (const EvalError&) { threw = true; }
    CHECK(threw);
    v = ev(ctx, "to(B, \"A\")");
    NEAR(v.at(0), 0.002, 1e-12);
    v = ev(ctx, "mean(C) + 2*i");
    NEAR(v.at(0), 252, 1e-12);
    v = ev(ctx, "-A^2");
    NEAR(v.at(3), -9, 1e-12);
    EQ(v.unit.symbol(), "h^2");
    v = ev(ctx, "C/A");
    EQ(v.unit.symbol(), "mV/h");
    v = ev(ctx, "deriv(C, A)");
    NEAR(v.at(1), 100, 1e-12);
    v = ev(ctx, "c_F * 1[mol]");
    EQ(v.unit.symbol(), "C");
    v = ev(ctx, "sin(90[°])");
    NEAR(v.at(0), 1.0, 1e-12);
    v = ev(ctx, "if(C > 250, 1, 0)");
    NEAR(v.at(1), 0, 0);
    NEAR(v.at(2), 1, 0);
    v = ev(ctx, "B*c_F/(c_R*298[K])");  // mA·C/J: still has units, no crash
    CHECK(!v.unit.isPlain());
}

static void testWorksheet() {
    Worksheet ws;
    Column& t = ws.addColumn(ColumnRole::X, "t", "h");
    t.data = {0, 0.5, 1};
    Column& i = ws.addColumn(ColumnRole::Y, "i", "mA");
    i.data = {1, 1, 1};
    Column& q = ws.addColumn(ColumnRole::Y, "Carica");
    q.formula = "integ(B, A)";
    Column& qc = ws.addColumn(ColumnRole::Y, "Carica C", "C");
    qc.formula = "C";  // depends on another formula column, converted to C
    qc.unitAuto = false;
    ws.recalc();
    EQ(ws.columns[2].formulaError, "");
    EQ(ws.columns[2].unit, "mAh");
    NEAR(ws.columns[2].data[2], 1.0, 1e-12);
    NEAR(ws.columns[3].data[2], 3.6, 1e-12);
    ws.columns[2].formula = "D";
    ws.columns[3].formula = "C";
    ws.recalc();
    CHECK(!ws.columns[2].formulaError.empty());
    Worksheet w2;
    Column& x = w2.addColumn(ColumnRole::X);
    x.formula = "linspace(0, 1, 11)";
    w2.recalc();
    CHECK(w2.columns[0].data.size() == 11);
}

static void testImport() {
    ImportResult r = readTable(SING_TEST_DATA "/civetta_2archi.txt", {});
    CHECK(r.ok);
    CHECK(r.columns.size() == 3);
    EQ(r.columns[0].longName, "freq");
    EQ(r.columns[0].unit, "Hz");
    EQ(r.columns[2].longName, "-Zim");
    EQ(r.columns[2].unit, "Ohm");
    std::string n, u;
    splitNameUnit("Ewe/V", n, u);
    EQ(n, "Ewe"); EQ(u, "V");
    splitNameUnit("I (µA)", n, u);
    EQ(n, "I"); EQ(u, "µA");
    splitNameUnit("Re(Z)/Ohm", n, u);
    EQ(n, "Re(Z)"); EQ(u, "Ohm");
    splitNameUnit("v/(mV/s)", n, u);
    EQ(n, "v"); EQ(u, "mV/s");
    ImportOptions o;
    o.decimal = ',';
    ImportResult r2 = parseTable("E;I\n0,1;2,5\n0,2;3,5\n", o);
    CHECK(r2.ok && r2.columns.size() == 2);
    NEAR(r2.columns[1].data[1], 3.5, 1e-12);
}

static void testZip() {
    // the three kinds of block: made with zlib
    auto bytes = [](std::initializer_list<int> l) { std::vector<uint8_t> v; for (int i : l) v.push_back(static_cast<uint8_t>(i)); return v; };
    std::string out;
    const auto fixed = bytes({0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x27, 0x01});
    CHECK(inflateRaw(fixed.data(), fixed.size(), out, 1000) && out == "hello hello hello hello");
    CHECK(!inflateRaw(fixed.data(), fixed.size(), out, 10));
    for (size_t n = 0; n < fixed.size() - 1; ++n) CHECK(!inflateRaw(fixed.data(), n, out, 1000));
    const auto stored = bytes({1, 3, 0, 0xfc, 0xff, 'a', 'b', 'c'});
    CHECK(inflateRaw(stored.data(), stored.size(), out, 1000) && out == "abc");
    const auto bad = bytes({7, 0, 0, 0, 0});
    CHECK(!inflateRaw(bad.data(), bad.size(), out, 1000));

    std::ifstream f(SING_TEST_DATA "/misure.xlsx", std::ios::binary);
    const std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    ZipReader z;
    CHECK(z.open(all) && z.has("xl/workbook.xml") && !z.has("manca"));
    CHECK(z.read("xl/workbook.xml", out) && out.find("Polarizzazione") != std::string::npos);
    CHECK(z.read("xl/worksheets/sheet2.xml", out) && out.find("</worksheet>") != std::string::npos);
    CHECK(!z.read("manca", out));
    CHECK(!z.open("PK") && !z.open(std::string(100, 'x')) && !z.open(all.substr(0, all.size() / 2)));
    // any damage: refused or read, never a crash
    unsigned seed = 1;
    for (int k = 0; k < 300; ++k) {
        std::string hurt = all;
        for (int j = 0; j < 4; ++j) {
            seed = seed * 1103515245u + 12345u;
            hurt[(seed >> 8) % hurt.size()] ^= static_cast<char>(1 + (seed >> 5) % 255);
        }
        if (z.open(hurt)) z.read("xl/worksheets/sheet2.xml", out);
    }
    CHECK(true);
}

static CellTable cellsOf(const std::vector<std::vector<std::string>>& rows) {
    CellTable t;  // "" empty, "#1.5" a number, anything else a text
    for (const auto& r : rows) {
        t.rows.emplace_back();
        for (const std::string& s : r) {
            Cell c;
            if (!s.empty() && s[0] == '#') c.kind = Cell::Kind::Number, c.number = std::stod(s.substr(1));
            else if (!s.empty()) c.kind = Cell::Kind::Text, c.text = static_cast<int>(t.strings.size()), t.strings.push_back(s);
            t.rows.back().push_back(c);
        }
    }
    return t;
}

static void testCellTable() {
    // a gap stays in its column; the first row may have one too
    ImportResult r = tableFromCells(cellsOf({{"E (V)", "I (mA)", "T"}, {"#1", "", "#3"}, {"#2", "#5", "#4"}, {"#3", "#6", "#5"}}), '.', 0);
    CHECK(r.ok && r.columns.size() == 3 && r.columns[0].longName == "E" && r.columns[1].unit == "mA" && r.columns[2].longName == "T");
    CHECK(r.columns[0].data == (std::vector<double>{1, 2, 3}) && std::isnan(r.columns[1].data[0]) && r.columns[1].data[2] == 6);
    // details above, a row of units, words, an empty column, a note below
    r = tableFromCells(cellsOf({{"Area", "#1.5"}, {}, {"Nome", "E", "", "I"}, {"", "V", "", "(µA)"}, {"a", "#1", "", "#2"}, {"b", "#3", "", "#4"}, {"fine"}}), '.', 0);
    CHECK(r.ok && r.columns.size() == 3 && r.columns[0].text == (std::vector<std::string>{"a", "b"}) && r.columns[0].longName == "Nome");
    CHECK(r.columns[2].longName == "I" && r.columns[2].unit == "µA" && r.columns[2].data == (std::vector<double>{2, 4}) && r.skippedRows == 1);
    // numbers as names, and numbers written as text
    r = tableFromCells(cellsOf({{"t (s)", "#25", "#50"}, {"#0", "1,5", "#2"}, {"#1", "2,5", "#3"}}), ',', 0);
    CHECK(r.ok && r.columns[1].longName == "25" && r.columns[1].data == (std::vector<double>{1.5, 2.5}));
    CHECK(seemsDecimalComma(cellsOf({{"1,5"}})) && !seemsDecimalComma(cellsOf({{"a, b"}, {"1.5"}})));
    // no names, rows left out, nothing
    r = tableFromCells(cellsOf({{"#1", "#2"}, {"#3", "#4"}}), '.', 1);
    CHECK(r.ok && r.columns[0].data == (std::vector<double>{3}) && r.columns[0].longName.empty());
    CHECK(!tableFromCells(cellsOf({{"solo", "parole"}}), '.', 0).ok && !tableFromCells({}, '.', 0).ok);
}

static void testSpline() {
    CubicSpline cs;
    CHECK(cs.build({0, 1, 3}, {1, 2, 0}));
    NEAR(cs(0.75), 1.875, 1e-12);
    NEAR(cs(2.25), 1.375, 1e-12);
    CHECK(cs.build({0, 1, 2, 4}, {0, 1, 0, 2}));
    NEAR(cs(3.0), -0.5, 1e-9);
    CHECK(cs.build({0.1, 0.2, 0.35, 0.5, 0.6}, {1, 3, 2, 5, 4}));
    NEAR(cs(0.225), 2.857204861111111, 1e-12);
    NEAR(cs(0.475), 4.552517361111111, 1e-12);
}

static std::vector<eis::cd> loadZ(const char* file, std::vector<double>& f) {
    ImportResult r = readTable(std::string(SING_TEST_DATA "/") + file, {});
    f = r.columns[0].data;
    std::vector<eis::cd> z;
    for (size_t k = 0; k < f.size(); ++k) z.push_back({r.columns[1].data[k], -r.columns[2].data[k]});
    return z;
}

static void testEis() {
    std::vector<double> f;
    auto z = loadZ("civetta_2archi.txt", f);
    eis::Circuit c("R1-p(R2,Q2)-p(R3,Q3)");
    CHECK(c.paramNames().size() == 7);
    eis::FitOptions opt;
    opt.nStarts = 20;
    eis::FitResult res = eis::fitCircuit(c, f, z, opt);
    std::printf("  civetta: R1=%.4g R2=%.4g Q2=%.4g n2=%.4g R3=%.4g Q3=%.4g n3=%.4g chi2r=%.4g (%s)\n", res.values[0],
                res.values[1], res.values[2], res.values[3], res.values[4], res.values[5], res.values[6],
                res.chi2Reduced, res.message.c_str());
    CHECK(res.chi2Reduced < 1e-4);
    NEAR(res.chi2Reduced, 7.29e-5, 0.02);
    NEAR(res.values[0], 14.96, 0.01);
    double ra = std::min(res.values[1], res.values[4]), rb = std::max(res.values[1], res.values[4]);
    NEAR(ra, 120.7, 0.01);
    NEAR(rb, 399.7, 0.01);
    CHECK(std::isfinite(res.stderr_[0]) && res.stderr_[0] > 0);

    eis::KKResult kk = eis::linKK(f, z);
    std::printf("  KK civetta: M=%d mu=%.4f rms=%.4f%% noise=%.4f%% ratio=%.3f %s\n", kk.M, kk.mu, kk.rmsResidualPct(),
                kk.noisePct(), kk.trendRatio(), kk.verdict().first.c_str());
    CHECK(kk.M == 21);
    NEAR(kk.mu, 0.822, 0.005);
    NEAR(kk.rmsResidualPct(), 0.737, 0.01);
    NEAR(kk.noisePct(), 0.779, 0.01);
    EQ(kk.verdict().first, "ok");

    // drift added -> warn or bad
    std::vector<eis::cd> zd = z;
    size_t N = zd.size();
    for (size_t k = 0; k < N; ++k) zd[k] += std::pow(static_cast<double>(k) / (N - 1), 3) * 60.0;
    eis::KKResult kd = eis::linKK(f, zd);
    std::printf("  KK con deriva: ratio=%.3f %s\n", kd.trendRatio(), kd.verdict().first.c_str());
    CHECK(kd.verdict().first != "ok");

    std::vector<double> f2;
    auto z2 = loadZ("esempio_randles.txt", f2);
    eis::Circuit r("R0-p(R1-W1,CPE1)");
    eis::guessInitial(r, f2, z2);
    eis::FitOptions o2;
    o2.nStarts = 10;
    eis::FitResult fr = eis::fitCircuit(r, f2, z2, o2);
    std::printf("  randles: R0=%.4g R1=%.4g W1=%.4g Q=%.4g n=%.4g\n", fr.values[0], fr.values[1], fr.values[2],
                fr.values[3], fr.values[4]);
    NEAR(fr.values[0], 10, 0.03);
    NEAR(fr.values[1], 100, 0.03);
    NEAR(fr.values[2], 50, 0.05);
    NEAR(fr.values[3], 2e-5, 0.05);
    NEAR(fr.values[4], 0.85, 0.02);
}

static void testVolt() {
    ImportOptions o;
    ImportResult r = readTable(SING_TEST_DATA "/cv_sintetica.txt", o);
    CHECK(r.ok);
    EQ(r.columns[1].unit, "µA");
    const auto& x = r.columns[0].data;
    const auto& y = r.columns[1].data;
    auto scans = volt::detectScans(x);
    CHECK(scans.size() == 2);
    CHECK(scans[0].start == 0 && scans[0].end == 400 && scans[1].start == 400 && scans[1].end == 800);
    struct Case { int work, neg; std::vector<double> ax; volt::BaselineKind k; double area, h, xp, fwhm; };
    std::vector<Case> cases = {
        {1, 0, {0.05, 0.45}, volt::BaselineKind::Linear, 8.862264615290178e-07, 9.999998874648252, 0.25, 0.08326071487899178},
        {2, 0, {0.45, 0.0}, volt::BaselineKind::Linear, -7.089813322601246e-07, -7.9999994997942885, 0.2, 0.08326071786639463},
        {1, 2, {0.05, 0.45}, volt::BaselineKind::Linear, 1.595002675845048e-06, 14.10230436969064, 0.23, 0.10888093463432622},
        {1, 0, {0.0, 0.1, 0.42, 0.5}, volt::BaselineKind::Spline, 8.858577375656183e-07, 9.998892418690865, 0.25, 0.083254472356797},
    };
    for (const Case& c : cases) {
        std::vector<double> xw, yw, ax, ay;
        CHECK(volt::getScan(x, y, scans, c.work, c.neg, xw, yw));
        volt::snapAnchors(xw, yw, c.ax, ax, ay);
        volt::IntegrationResult ir = volt::integrate(xw, yw, c.k, ax, ay, 1.0, 1e-6, 0.1);
        NEAR(ir.areaVA, c.area, 1e-9);
        NEAR(ir.chargeC, c.area / 0.1, 1e-9);
        NEAR(ir.metrics.height, c.h, 1e-9);
        NEAR(ir.metrics.xPeak, c.xp, 1e-9);
        CHECK(ir.metrics.fwhm.has_value());
        if (ir.metrics.fwhm) NEAR(*ir.metrics.fwhm, c.fwhm, 1e-9);
    }
}

static void testStats() {
    stats::Descriptive d = stats::describe({1, 2, 3, 4, 5, kNaN});
    CHECK(d.n == 5 && d.missing == 1);
    NEAR(d.mean, 3, 1e-12);
    NEAR(d.sd, std::sqrt(2.5), 1e-12);
    NEAR(d.q1, 2, 1e-12);
    auto lf = stats::linearRegression({1, 2, 3, 4}, {2.1, 3.9, 6.2, 7.8});
    NEAR(lf.slope, 1.94, 1e-9);
    NEAR(lf.intercept, 0.15, 1e-9);
    auto pf = stats::polynomialRegression({0, 1, 2, 3, 4}, {1, 2, 5, 10, 17}, 2);
    NEAR(pf.coeffs[0], 1, 1e-9);
    CHECK(std::fabs(pf.coeffs[1]) < 1e-9);
    NEAR(pf.coeffs[2], 1, 1e-9);
    // scipy.stats.ttest_ind([1,2,3,4,5],[2,4,6,8,10]) -> t=-1.8973665961, p=0.0943497
    auto tt = stats::tTestTwoSample({1, 2, 3, 4, 5}, {2, 4, 6, 8, 10}, true);
    NEAR(tt.t, -1.8973665961, 1e-8);
    NEAR(tt.p, 0.0943497, 1e-5);
    // scipy.stats.f_oneway([1,2,3],[2,3,4],[5,6,7]) -> F=13.0, p=0.00659
    auto an = stats::anovaOneWay({{1, 2, 3}, {2, 3, 4}, {5, 6, 7}});
    NEAR(an.F, 13.0, 1e-9);
    NEAR(an.p, 0.006591, 1e-3);
    auto pc = stats::pearson({1, 2, 3, 4, 5}, {2, 1, 4, 3, 5});
    NEAR(pc.r, 0.8, 1e-12);
    NEAR(pc.p, 0.104088, 1e-4);
    std::vector<double> x, y;
    for (int k = 0; k < 40; ++k) {
        x.push_back(k * 0.1);
        y.push_back(3.0 * std::exp(-x.back() / 1.5) + 0.5);
    }
    auto names = stats::formulaParameters("y0 + A*exp(-x/t)");
    CHECK(names.size() == 3);
    auto uf = stats::fitUserFunction("y0 + A*exp(-x/t)", names, {0, 1, 1}, x, y);
    NEAR(uf.values[0], 0.5, 1e-6);
    NEAR(uf.values[1], 3.0, 1e-6);
    NEAR(uf.values[2], 1.5, 1e-6);
    auto sg = stats::savitzkyGolay({1, 2, 3, 4, 5, 6, 7}, 5, 2);
    NEAR(sg[3], 4, 1e-9);
    NEAR(sg[0], 1, 1e-9);
}


#include "electro/battery.h"
#include "electro/kinetics.h"
#include "electro/methods.h"
static void testKinetics() {
    namespace k = sing::kin;
    std::vector<double> E, I;
    for (int j = 0; j <= 300; ++j) {
        double e = -0.1 + 0.002 * j;
        double noise = 1 + 0.005 * std::sin(17.0 * j);
        E.push_back(e);
        I.push_back(k::butlerVolmer(e, 1e-6, 0.6, 0.4, 0.2, 1, 298.15) * noise);
    }
    double bA = std::log(10.0) * k::kR * 298.15 / (0.6 * k::kF), bC = std::log(10.0) * k::kR * 298.15 / (0.4 * k::kF);
    k::TafelResult t = k::tafel(E, I, 0.12, 0.3, 0.12, 0.3);
    CHECK(t.anodic.ok && t.cathodic.ok);
    CHECK(std::fabs(t.anodic.bVdec / bA - 1) < 0.03);
    CHECK(std::fabs(t.cathodic.bVdec / bC - 1) < 0.03);
    CHECK(std::fabs(t.eCorr - 0.2) < 0.005);
    CHECK(std::fabs(std::log10(t.iCorr) + 6) < 0.05);
    CHECK(std::fabs(t.anodic.alpha - 0.6) < 0.02);
    k::BVResult b = k::fitButlerVolmer(E, I);
    CHECK(b.ok);
    CHECK(std::fabs(b.i0 / 1e-6 - 1) < 0.02);
    CHECK(std::fabs(b.alphaA - 0.6) < 0.005);
    CHECK(std::fabs(b.alphaC - 0.4) < 0.005);
    CHECK(std::fabs(b.eEq - 0.2) < 0.001);
    std::printf("  Tafel: ba %.1f mV/dec (vero %.1f), bc %.1f (vero %.1f), Ecorr %.4f V, icorr %.3g A\n",
                1e3 * t.anodic.bVdec, 1e3 * bA, 1e3 * t.cathodic.bVdec, 1e3 * bC, t.eCorr, t.iCorr);
    std::printf("  BV: i0 %.4g ± %.2g, aa %.4f ± %.2g, ac %.4f ± %.2g, Eeq %.5f, rms rel %.3g\n", b.i0, b.seI0, b.alphaA,
                b.seAlphaA, b.alphaC, b.seAlphaC, b.eEq, b.rmsRel);
}

#include <clocale>
// The GUI runs with the system locale: parsing must not depend on it.
static // Against SciPy 1.17 (type III sums of squares and components: against NumPy).
void testMoreTests() {
    namespace st = sing::stats;
    const st::Groups g = {{10.001,10.299,9.726,9.109,9.545,9.008,10.06,11.34}, {10.462,10.269,11.935,11.735,11.358,9.804,11.156}, {13.056,11.425,12.134,10.979,11.468,11.027,12.312,11.486,12.717}, {10.792,9.933,4.108,9.053,10.279,10.683}};
    NEAR(st::levene(g).statistic, 1.0052529764753748, 1e-08);
    NEAR(st::levene(g).p, 0.40621692983879776, 1e-08);
    NEAR(st::welchAnova(g).statistic, 9.806658197275025, 1e-08);
    NEAR(st::welchAnova(g).p, 0.001275578962100754, 1e-08);
    NEAR(st::kruskalWallis(g).statistic, 17.206733230926773, 1e-08);
    NEAR(st::kruskalWallis(g).p, 0.0006408125024992633, 1e-08);
    NEAR(st::studentizedRangeSurvival(3.5, 3, 10), 0.07710331083841038, 1e-07);
    NEAR(st::studentizedRangeSurvival(4.2, 5, 20), 0.05235357667356144, 1e-07);
    NEAR(st::studentizedRangeSurvival(1.0, 4, 7), 0.8912066756783746, 1e-07);
    NEAR(st::studentizedRangeSurvival(6, 3, 2), 0.09209380424648683, 1e-07);
    NEAR(st::studentizedRangeSurvival(3.6, 8, 200), 0.1827697488910216, 1e-07);
    NEAR(st::studentizedRangeSurvival(9, 3, 1), 0.14838306535248957, 1e-07);
    NEAR(st::studentizedRangeQuantile(0.95, 4, 26), 3.8796401494995, 1e-06);
    {
        const auto p = st::compareAll(g, st::PostHoc::Tukey);
        NEAR(p[0].p, 0.40288980027995425, 1e-7);
        NEAR(p[1].p, 0.02325519206262605, 1e-7);
        NEAR(p[1].low, -3.70113419889593, 1e-6);
        NEAR(p[1].high, -0.21664357888184904, 1e-6);
        NEAR(p[2].p, 0.7191880896943641, 1e-7);
        NEAR(p[3].p, 0.5445427179551732, 1e-7);
        NEAR(p[3].low, -2.691959581692318, 1e-6);
        NEAR(p[3].high, 0.9218960896288293, 1e-6);
        NEAR(p[4].p, 0.08331784452794988, 1e-7);
        NEAR(p[5].p, 0.003001629320242616, 1e-7);
    }
    {
        const auto p = st::compareAll(g, st::PostHoc::GamesHowell);
        NEAR(p[0].p, 0.07896349580404616, 1e-7);
        NEAR(p[1].p, 0.00037613963710092513, 1e-7);
        NEAR(p[1].low, -2.9987841713700103, 1e-6);
        NEAR(p[1].high, -0.9189936064077691, 1e-6);
        NEAR(p[2].p, 0.8951952492931717, 1e-7);
        NEAR(p[3].p, 0.15727825037993237, 1e-7);
        NEAR(p[3].low, -2.0342536262427338, 1e-6);
        NEAR(p[3].high, 0.26419013417924475, 1e-6);
        NEAR(p[4].p, 0.4089101274464133, 1e-7);
        NEAR(p[5].p, 0.1578588572762245, 1e-7);
    }
    {
        const auto p = st::compareAll(g, st::PostHoc::Bonferroni);
        NEAR(p[0].p, 0.746894229760302, 1e-8);
        NEAR(p[1].p, 0.028739449614124654, 1e-8);
        NEAR(p[2].p, 1.0, 1e-8);
        NEAR(p[3].p, 1.0, 1e-8);
        NEAR(p[4].p, 0.11411069536693164, 1e-8);
        NEAR(p[5].p, 0.0034122297684959797, 1e-8);
    }
    {
        const auto p = st::compareAll(g, st::PostHoc::Holm);
        NEAR(p[0].p, 0.373447114880151, 1e-8);
        NEAR(p[1].p, 0.02394954134510388, 1e-8);
        NEAR(p[2].p, 0.38132647643980777, 1e-8);
        NEAR(p[3].p, 0.38132647643980777, 1e-8);
        NEAR(p[4].p, 0.07607379691128775, 1e-8);
        NEAR(p[5].p, 0.0034122297684959797, 1e-8);
    }
    {
        const auto p = st::compareAll(g, st::PostHoc::Dunn);
        NEAR(p[0].p, 0.19831814684733115, 1e-8);
        NEAR(p[1].p, 0.0015970006273270001, 1e-8);
        NEAR(p[2].p, 0.9092933331612927, 1e-8);
        NEAR(p[3].p, 0.2676912619664368, 1e-8);
        NEAR(p[4].p, 0.25846389143604204, 1e-8);
        NEAR(p[5].p, 0.005875230778973288, 1e-8);
    }
    NEAR(st::mannWhitney(g[0], g[1]).statistic, 8.0, 1e-08);
    NEAR(st::mannWhitney(g[0], g[1]).p, 0.020512820512820513, 1e-08);
    const std::vector<double> ta = {10.0,10.0,10.0,9.0,10.0,9.0,10.0,11.0}, tb = {13.0,11.0,12.0,11.0,11.0,11.0,12.0,11.0,13.0};
    NEAR(st::mannWhitney(ta, tb).p, 0.0009853568029655113, 1e-08);
    const std::vector<double> before = {13.056,11.425,12.134,10.979,11.468,11.027,12.312,11.486,12.717}, after = {13.574,11.312,12.321,11.064,10.431,11.112,11.932,10.555,12.667};
    NEAR(st::wilcoxonPaired(before, after).statistic, 17.0, 1e-08);
    NEAR(st::wilcoxonPaired(before, after).p, 0.553268714219993, 1e-08);
    NEAR(st::wilcoxonPaired({1.1, 2.3, 3.2, 4.8, 5.1, 6.4}, {1, 2.1, 2.9, 4.4, 5.6, 5.8}).p, 0.3125, 1e-8);
    const std::vector<double> before2 = {13.0,11.5,12.0,11.0,11.5,11.0,12.5,11.5,12.5}, after2 = {13.5,11.5,12.5,11.0,10.5,11.0,12.0,10.5,12.5};
    NEAR(st::wilcoxonPaired(before2, after2).p, 0.40762594770278093, 1e-08);
    const st::Groups fr = {{-0.1,0.1,0.1,-1.2,0.1,1.4,-1.5,0.9,0.1,-0.6}, {2.5,1.3,-0.7,0.6,1.1,0.3,1.2,0.4,1.2,1.9}, {0.3,1.2,0.5,1.1,-0.2,0.4,0.8,1.9,2.1,-0.3}, {0.7,2.1,-0.5,1.0,1.4,2.8,2.2,1.2,1.1,1.2}};
    NEAR(st::friedman(fr).statistic, 8.039999999999992, 1e-08);
    NEAR(st::friedman(fr).p, 0.04519221940437148, 1e-08);
    NEAR(st::shapiroWilk(g[0]).statistic, 0.9321690969193064, 1e-06);
    NEAR(st::shapiroWilk(g[0]).p, 0.5360251530103153, 2e-06);
    NEAR(st::shapiroWilk(g[3]).statistic, 0.7076561114497811, 1e-06);
    NEAR(st::shapiroWilk(g[3]).p, 0.007436119470790894, 2e-06);
    NEAR(st::shapiroWilk(ta).statistic, 0.8104249751235143, 1e-06);
    NEAR(st::shapiroWilk(ta).p, 0.03697051132466415, 2e-06);
    const std::vector<double> three = {1.0,2.0,4.5};
    NEAR(st::shapiroWilk(three).statistic, 0.9423076923076923, 1e-06);
    NEAR(st::shapiroWilk(three).p, 0.5367371250662004, 2e-06);
    const std::vector<double> five = {1.0,2.2,2.9,7.0,7.5};
    NEAR(st::shapiroWilk(five).statistic, 0.8668121154849087, 1e-06);
    NEAR(st::shapiroWilk(five).p, 0.2537537982851421, 2e-06);
    const std::vector<double> many = {0.245,2.047,0.728,0.025,1.327,0.492,2.952,0.843,0.977,0.434,0.019,5.384,0.469,2.07,0.147,2.742,0.014,0.858,0.092,0.186,1.591,2.65,0.678,1.455,1.083,0.477,2.231,1.838,0.341,0.725,1.148,1.148,0.083,5.289,0.004,1.405,1.284,0.285,0.679,0.372,0.016,0.807,1.199,1.149,4.46,0.168,0.191,0.584,0.213,0.552,2.793,1.342,0.598,0.748,5.849,0.546,1.131,1.881,1.248,1.212};
    NEAR(st::shapiroWilk(many).statistic, 0.7716433284835809, 1e-06);
    NEAR(st::shapiroWilk(many).p, 2.8328589716538138e-08, 2e-06);
    NEAR(st::andersonDarling(many).statistic, 4.02767156959996, 1e-08);
    NEAR(st::normalQuantile(1e-10), -6.361340902404056, 1e-09);
    NEAR(st::normalQuantile(0.001), -3.090232306167813, 1e-09);
    NEAR(st::normalQuantile(0.02), -2.053748910631823, 1e-09);
    NEAR(st::normalQuantile(0.3), -0.5244005127080409, 1e-09);
    NEAR(st::normalQuantile(0.5), 0.0, 1e-09);
    NEAR(st::normalQuantile(0.9), 1.2815515655446004, 1e-09);
    NEAR(st::normalQuantile(0.99999), 4.264890793923841, 1e-09);
    const std::vector<double> y2 = {4.415,5.659,4.674,4.969,4.024,4.124,3.733,6.454,5.608,6.28,5.708,5.283,5.404,5.264,6.405,6.175,6.22,5.573,6.216,7.692,6.297,6.068,6.902,7.544};
    const std::vector<int> fa = {0,0,0,0,0,0,0,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2,2,2}, fb = {0,0,0,0,1,1,1,0,0,0,0,0,1,1,0,0,0,0,1,1,1,1,1,1};
    const auto t = st::anovaTwoWay(y2, fa, fb, true);
    NEAR(t.a.ss, 15.92172154275896, 1e-08);
    NEAR(t.a.p, 1.8752165168955671e-06, 1e-08);
    NEAR(t.b.ss, 0.38429117908496746, 1e-08);
    NEAR(t.b.p, 0.2447457705925975, 1e-08);
    NEAR(t.ab.ss, 3.0643583645557184, 1e-08);
    NEAR(t.ab.p, 0.011613984071221805, 1e-08);
    NEAR(st::anovaTwoWay(y2, fa, fb, false).a.p, 1.2433415444904675e-05, 1e-08);
    {
        sing::Mat m(7, 4);
        m.a = {-2.463,1.691,1.583,1.547,4.138,1.909,1.969,1.782,1.083,-0.821,-0.353,-0.503,-2.565,2.419,0.83,1.142,1.462,1.122,1.309,1.689,0.757,1.511,1.673,1.898,3.884,2.225,1.561,1.566};
        const auto r = st::pca(m, true);
        NEAR(r.eigenvalue[0], 2.7137042237264417, 1e-9);
        NEAR(r.share[1], 0.25912160372082954, 1e-9);
        NEAR(r.scores(2, 0), -3.584563840957729, 1e-9);
        NEAR(r.loadings(1, 0), 0.5359620205458177, 1e-9);
    }
    {
        sing::Mat m(4, 7);
        m.a = {-2.463,4.138,1.083,-2.565,1.462,0.757,3.884,1.691,1.909,-0.821,2.419,1.122,1.511,2.225,1.583,1.969,-0.353,0.83,1.309,1.673,1.561,1.547,1.782,-0.503,1.142,1.689,1.898,1.566};
        const auto r = st::pca(m, false);
        NEAR(r.eigenvalue[0], 11.617072578076128, 1e-9);
        NEAR(r.share[1], 0.04119295681360979, 1e-9);
        NEAR(r.scores(2, 0), 1.277931886947103, 1e-9);
        NEAR(r.loadings(1, 0), -0.3282447058057313, 1e-9);
    }
    NEAR(st::normalQuantile(0.5) + 1, 1, 1e-12);
    // letters: 1 and 2 differ, 0 from none
    CHECK((st::letters({2, 3, 1}, {{0, 1, 0, 0, 0, 0.3}, {0, 2, 0, 0, 0, 0.4}, {1, 2, 0, 0, 0, 0.01}}) == std::vector<std::string>{"ab", "a", "b"}));
    CHECK((st::letters({1, 2, 3}, {{0, 1, 0, 0, 0, 0.01}, {0, 2, 0, 0, 0, 0.01}, {1, 2, 0, 0, 0, 0.01}}) == std::vector<std::string>{"c", "b", "a"}));
    CHECK((st::letters({1, 2, 3}, {{0, 1, 0, 0, 0, 1}, {0, 2, 0, 0, 0, 1}, {1, 2, 0, 0, 0, 1}}) == std::vector<std::string>{"a", "a", "a"}));
    auto refused = [](auto f) {
        try {
            f();
        } catch (const std::invalid_argument& e) {
            return std::string(e.what()).size() > 5;
        }
        return false;
    };
    CHECK(refused([] { st::levene({{1, 2}, {3}}); }));
    CHECK(refused([] { st::kruskalWallis({{1, 1}, {1, 1}}); }));
    CHECK(refused([] { st::compareAll({{1, 1}, {2, 2}}, st::PostHoc::Tukey); }));
    CHECK(refused([] { st::wilcoxonPaired({1, 2, 3}, {1, 2, 3}); }));
    CHECK(refused([] { st::anovaTwoWay({1, 2, 3}, {0, 0, 1}, {0, 1, 0}, true); }));   // a combination is missing
    CHECK(refused([] { st::anovaTwoWay({1, 2, 3, 5}, {0, 0, 1, 1}, {0, 1, 0, 1}, true); }));  // one value for each
    CHECK(st::anovaTwoWay({1, 2, 3, 5}, {0, 0, 1, 1}, {0, 1, 0, 1}, false).error.df == 1);
    CHECK(refused([] { st::shapiroWilk({1, 1, 1}); }));
    CHECK(std::isnan(st::andersonDarling({1, 2, 3}).p));
    CHECK(refused([] { sing::Mat m(4, 2, 1.0); st::pca(m, true); }));
    {
        // large and of rank 3: the directions stay at right angles
        sing::Mat m(90, 60);
        for (int i = 0; i < 90; ++i)
            for (int j = 0; j < 60; ++j) m(i, j) = std::sin(i * 0.31) * j + std::cos(i * 0.9) * std::sin(j * 0.4) + i * 0.01 * std::cos(j * 1.0);
        const auto p = st::pca(m, false);
        CHECK(p.share.size() == 3);
        const auto one = p.loadings.transposed() * p.loadings, back = p.scores * p.loadings.transposed();
        bool good = true;
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b) good = good && std::fabs(one(a, b) - (a == b)) < 1e-9;
        for (int i = 0; i < 90; ++i)
            for (int j = 0; j < 60; ++j) good = good && std::fabs(back(i, j) + p.mean[static_cast<size_t>(j)] - m(i, j)) < 1e-9;
        CHECK(good);
    }
    // the components give the data back
    sing::Mat m(5, 3);
    for (int i = 0; i < 15; ++i) m.a[static_cast<size_t>(i)] = std::sin(i * 1.7) * (i % 3 + 1);
    const auto pc = st::pca(m, true);
    const auto back = pc.scores * pc.loadings.transposed();
    NEAR(back(3, 1) * pc.scale[1] + pc.mean[1], m(3, 1), 1e-10);
}

// Against SciPy 1.17 (butter, sosfiltfilt, iirnotch, periodogram, welch).
void testSignals() {
    namespace dsp = sing::dsp;
    const std::vector<double> y = {2.041,1.835,2.825,0.618,-2.445,-4.265,-5.671,-3.534,-2.069,1.783,0.335,-2.626,-4.478,-4.489,-3.157,-1.238,-0.27,-2.215,-3.865,-5.6,-4.876,-0.926,1.909,1.846,-0.077,-2.141,-1.706,-1.234,0.944,4.214,3.727,1.663,-0.057,-0.939,-0.065,3.043,2.461,3.838,1.074,-3.193,-4.343,-2.818,-0.81,0.337,0.675,-1.213,-2.401,-3.044,-1.983,1.595,3.59,2.933,1.651,-0.356,-1.923,-1.798,0.912,0.595,1.51,0.104,-4.118,-5.371,-5.386,-2.135,-2.017,-2.75,-3.967,-5.388,-8.822,-8.33,-5.496,-3.978,-2.25,-5.397,-7.612,-9.898,-7.462,-4.965,-3.236,-4.861,-5.164,-6.973,-7.418,-5.21,-2.331,-0.895,-1.646,-4.459,-5.642,-8.262,-7.748,-5.529,-3.257,-2.676,-5.965,-10.238,-11.363,-9.0,-5.693,-3.457,-3.812,-5.587,-8.363,-8.626,-8.232,-5.539,-3.657,-3.196,-5.065,-5.037,-4.579,-1.854,-1.327,0.297,-0.438,-2.025,-6.814,-6.64,-4.307,-3.034};
    const double rate = 50;
    {
        std::vector<std::complex<double>> a(y.begin(), y.begin() + 15);
        dsp::fft(a);
        NEAR(a[1].real(), 9.648136895999624, 1e-10);
        NEAR(a[1].imag(), -3.8227242908332872, 1e-10);
        NEAR(a[7].real(), 2.892830685653199, 1e-10);
        NEAR(a[7].imag(), -2.572351623718023, 1e-10);
        dsp::fft(a, true);
        NEAR(a[4].real(), y[4], 1e-12);
    }
    {
        const auto p = dsp::spectrum(y, rate, {dsp::Window::Rectangular, dsp::Detrend::Mean, 1});
    NEAR(    p.density[17], 8.426884002582778, 1e-08);
    NEAR(    p.density[60], 0.0003705134999999996, 1e-08);
    NEAR(    p.amplitude[17], 2.6499817613496224, 1e-08);
    }
    {
        const auto p = dsp::spectrum(y, rate, {dsp::Window::Hann, dsp::Detrend::Mean, 1});
    NEAR(    p.density[17], 6.02685772852219, 1e-08);
    NEAR(    p.density[60], 0.0012541400722183573, 1e-08);
    NEAR(    p.amplitude[17], 2.7447353534817767, 1e-08);
    }
    {
        const auto p = dsp::spectrum(y, rate, {dsp::Window::Hamming, dsp::Detrend::Mean, 1});
    NEAR(    p.density[17], 6.565180497730437, 1e-08);
    NEAR(    p.density[60], 0.0008530162470633633, 1e-08);
    NEAR(    p.amplitude[17], 2.7305672930297913, 1e-08);
    }
    {
        const auto p = dsp::spectrum(y, rate, {dsp::Window::Blackman, dsp::Detrend::Mean, 1});
    NEAR(    p.density[17], 5.21459034945328, 1e-08);
    NEAR(    p.density[60], 0.0015280267341517997, 1e-08);
    NEAR(    p.amplitude[17], 2.7392718490259353, 1e-08);
    }
    {
        const auto p = dsp::spectrum(y, rate, {dsp::Window::FlatTop, dsp::Detrend::Mean, 1});
    NEAR(    p.density[17], 2.287847443469728, 1e-08);
    NEAR(    p.density[60], 0.000661396803091432, 1e-08);
    NEAR(    p.amplitude[17], 2.6810676816078147, 1e-08);
    }
    {
        const auto p = dsp::spectrum(y, rate, {dsp::Window::Hann, dsp::Detrend::Line, 5});
    NEAR(    p.density[7], 0.3047824724894131, 1e-08);
    NEAR(    p.f[7], 8.75, 1e-08);
        CHECK(p.phase.empty() && p.f.size() == 21);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Low, 4, 5, 0, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 2.0410335642386226, 1e-07);
    NEAR(    r[57], -0.5425003888989707, 1e-07);
    NEAR(    r[119], -3.0338760139492953, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.04913333714179265, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Low, 3, 0.7, 0, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 1.8202070788095812, 1e-07);
    NEAR(    r[57], -2.0537238249364393, 1e-07);
    NEAR(    r[119], -3.096892486108741, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Low, 1, 10, 0, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 2.0409999999999995, 1e-07);
    NEAR(    r[57], 0.7322681690355173, 1e-07);
    NEAR(    r[119], -3.0339999999999994, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.7044811383023659, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::High, 5, 8, 0, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 1.4656399155654753e-05, 1e-07);
    NEAR(    r[57], -0.5853341479959919, 1e-07);
    NEAR(    r[119], -2.997588855757627e-05, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.174308400738697, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::High, 2, 0.5, 0, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], -0.07668652809680537, 1e-07);
    NEAR(    r[57], 3.22592902555712, 1e-07);
    NEAR(    r[119], -0.031838849112227265, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.9999801076240634, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Band, 3, 4, 9, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], -0.0013858870342269292, 1e-07);
    NEAR(    r[57], 2.1382645391811033, 1e-07);
    NEAR(    r[119], 0.0020513554352975527, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.9987348550358734, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Band, 1, 1, 20, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], -0.008682050520171389, 1e-07);
    NEAR(    r[57], 2.583362006991011, 1e-07);
    NEAR(    r[119], 0.002072739420578395, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.9996161555656925, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Stop, 2, 6, 8, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 2.076982720395416, 1e-07);
    NEAR(    r[57], -1.7628035126686121, 1e-07);
    NEAR(    r[119], -3.0435140595007835, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 7.338336409106711e-06, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Stop, 3, 1, 20, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 1.9961394347820396, 1e-07);
    NEAR(    r[57], -1.9293836440338084, 1e-07);
    NEAR(    r[119], -3.0019019099324273, 1e-07);
    }
    {
        const auto f = dsp::butterworth(dsp::Pass::Low, 8, 12, 0, rate);
        const auto r = dsp::filtered(f, y, 40);
    NEAR(    r[0], 2.0410250014236024, 1e-07);
    NEAR(    r[57], 1.4428568812027127, 1e-07);
    NEAR(    r[119], -3.0339741293589824, 1e-07);
    NEAR(    dsp::gain(f, 7, rate), 0.9999841953654083, 1e-07);
    }
    {
        const auto r = dsp::filtered(dsp::notch(12.5, 2, rate), y, 40);
    NEAR(    r[0], 2.041706804641537, 1e-07);
    NEAR(    r[57], 0.7676740458292306, 1e-07);
    NEAR(    r[119], -3.032970370844938, 1e-07);
    }
    // a sine is found with its amplitude and phase, and points that are not even
    std::vector<double> t, v, holes;
    for (int i = 0; i < 1000; ++i) {
        t.push_back(i * 1e-3);
        v.push_back(2 + 0.5 * std::cos(2 * 3.14159265358979 * 50 * t.back() + 1));
        holes.push_back(i % 97 == 5 ? NAN : v.back());
    }
    auto s = dsp::sampled(t, v);
    CHECK(!s.resampled);
    NEAR(s.rate(), 1000, 1e-9);
    auto p = dsp::spectrum(s.y, s.rate(), {dsp::Window::Hann, dsp::Detrend::Mean, 1});
    auto peak = dsp::tones(p, 5);
    CHECK(peak.size() == 1);
    NEAR(peak[0].f, 50, 1e-9);
    NEAR(peak[0].amplitude, 0.5, 1e-9);
    NEAR(p.phase[50], 180 / 3.14159265358979, 1e-6);
    s = dsp::sampled(t, holes);
    CHECK(s.resampled && s.y.size() == 1000);
    NEAR(s.at(0.0055), (s.y[5] + s.y[6]) / 2, 1e-9);
    std::vector<double> back(t.rbegin(), t.rend()), vb(v.rbegin(), v.rend());
    CHECK(dsp::sampled(back, vb).y == v);
    // the mains go, the level stays, ends included
    const auto clean = dsp::filtered(dsp::mains(50, 10, 5, 1000), v);
    double worst = 0;
    for (size_t i = 200; i < 800; ++i) worst = std::max(worst, std::fabs(clean[i] - 2));
    CHECK(worst < 0.01);
    CHECK(dsp::mains(50, 2, 20, 1000).size() == 9);
    NEAR(dsp::aliasOf(50, 40), 10, 1e-12);
    NEAR(dsp::aliasOf(50, 1000), 50, 1e-12);
    // a straight line passes unchanged through a low-pass, up to its ends
    std::vector<double> line;
    for (int i = 0; i < 300; ++i) line.push_back(3 + 0.1 * i);
    const auto same = dsp::filtered(dsp::butterworth(dsp::Pass::Low, 4, 2, 0, 100), line);
    NEAR(same.front(), line.front(), 1e-3);
    NEAR(same.back(), line.back(), 1e-3);
    NEAR(same[150], line[150], 1e-6);
    auto refused = [](auto f) {
        try {
            f();
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    CHECK(refused([] { dsp::butterworth(dsp::Pass::Low, 4, 60, 0, 100); }));
    CHECK(refused([] { dsp::butterworth(dsp::Pass::Band, 4, 20, 10, 100); }));
    CHECK(refused([] { dsp::notch(50, 2, 80); }));
    CHECK(refused([] { dsp::sampled({1, 2, 3, 4, 5, 4, 3, 2, 1}, {1, 2, 3, 4, 5, 4, 3, 2, 1}); }));
    CHECK(refused([] { dsp::sampled({1, 2, 3}, {1, 2, 3}); }));
    CHECK(refused([] { dsp::sampled({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 1e6}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}); }));
}

void testLocale() {
    const char* loc = std::setlocale(LC_ALL, "it_IT.UTF-8");
    if (!loc) loc = std::setlocale(LC_ALL, "");
    CHECK(sing::parseUnit("Ω").ok);
    CHECK(sing::parseUnit("kΩ·cm²").ok);
    CHECK(sing::parseUnit("µA").ok);
    double v = 0;
    CHECK(sing::parseNumber("1.5", '.', v) && v == 1.5);
    CHECK(sing::parseNumber("2,25", ',', v) && v == 2.25);
    CHECK(sing::parseNumber("NaN", '.', v) && std::isnan(v));
    CHECK(!sing::parseNumber("1.5x", '.', v));
    EQ(sing::formatWithPrefix(1.5e-6, "C"), "1.5 µC");
    sing::Worksheet w;
    w.addColumn(sing::ColumnRole::X, "x", "mV").data = {1, 2};
    w.addColumn().formula = "A*1.5";
    w.recalc();
    CHECK(w.columns[1].formulaError.empty() && w.columns[1].data.size() == 2 && w.columns[1].data[1] == 3.0);
    std::setlocale(LC_ALL, "C");
}

// The standard functions added to formulas: values, and units where they keep one.
static void testMoreFunctions() {
    auto run = [](const char* f, const char* unitA = "") {
        sing::Worksheet w;
        w.addColumn(sing::ColumnRole::X, "x", unitA).data = {1, 2, 2, 4, 5};
        w.addColumn(sing::ColumnRole::Y, "y").data = {0.5, -1.5, 2.25, 3, 10};
        w.addColumn().formula = f;
        w.recalc();
        const sing::Column& c = w.columns[2];
        if (!c.formulaError.empty()) std::printf("  %s: %s\n", f, c.formulaError.c_str());
        return c;
    };
    auto first = [&](const char* f) {
        const sing::Column& c = run(f);
        return c.data.empty() ? std::nan("") : c.data[0];
    };
    NEAR(first("prod(A)"), 80, 1e-12);
    NEAR(first("sumsq(A)"), 50, 1e-12);
    NEAR(first("geomean(A)"), std::pow(80.0, 0.2), 1e-12);
    NEAR(first("harmean(A)"), 5 / (1 + 0.5 + 0.5 + 0.25 + 0.2), 1e-12);
    NEAR(first("mode(A)"), 2, 1e-12);
    NEAR(first("stdp(A)"), std::sqrt(2.16), 1e-12);
    NEAR(first("varp(A)"), 2.16, 1e-12);
    NEAR(first("quantile(A, 0.5)"), 2, 1e-12);
    NEAR(first("quartile(A, 2)"), 2, 1e-12);
    NEAR(first("iqr(A)"), 2, 1e-12);
    NEAR(first("cv(A)"), 100 * std::sqrt(2.7) / 2.8, 1e-12);
    NEAR(first("fact(5)"), 120, 1e-12);
    NEAR(first("comb(5, 2)"), 10, 1e-12);
    NEAR(first("perm(5, 2)"), 20, 1e-12);
    NEAR(first("gcd(12, 18) + lcm(4, 6)"), 18, 1e-12);
    NEAR(first("logn(8, 2)"), 3, 1e-12);
    NEAR(first("exp10(2)"), 100, 1e-12);
    NEAR(first("sind(30) + cosd(60)"), 1, 1e-12);
    NEAR(first("atand(1)"), 45, 1e-12);
    NEAR(first("cot(1)"), 1 / std::tan(1.0), 1e-12);
    NEAR(first("signif(123456, 2)"), 120000, 1e-12);
    NEAR(first("logistic(0)"), 0.5, 1e-12);
    const sing::Column& tr = run("trunc(B)");
    CHECK(tr.data.size() == 5 && tr.data[1] == -1 && tr.data[2] == 2);
    const sing::Column& fr = run("frac(B)");
    NEAR(fr.data[2], 0.25, 1e-12);
    const sing::Column& cl = run("clip(B, 0, 3)");
    CHECK(cl.data[1] == 0 && cl.data[4] == 3 && cl.data[0] == 0.5);
    const sing::Column& cm = run("cummax(B)");
    CHECK(cm.data[1] == 0.5 && cm.data[4] == 10);
    const sing::Column& cp = run("cumprod(A)");
    CHECK(cp.data[4] == 80);
    const sing::Column& rk = run("rank(A)");
    CHECK(rk.data[0] == 1 && rk.data[1] == 2.5 && rk.data[4] == 5);
    const sing::Column& z = run("zscore(A)");
    NEAR(z.data[4], (5 - 2.8) / std::sqrt(2.7), 1e-12);
    const sing::Column& nn = run("if(A > 3, nan, A)");
    CHECK(std::isnan(nn.data[3]) && nn.data[0] == 1);
    // units: kept by trunc, clip, cummax, iqr; squared by sqr and sumsq
    EQ(run("trunc(A)", "mV").unit, "mV");
    EQ(run("sqr(A)", "mV").unit, "mV^2");
    EQ(run("sumsq(A)", "mA").unit, "mA^2");
    EQ(run("iqr(A)", "s").unit, "s");
}

// C(1): one cell of a column, as a number with the column's unit.
static void testCells() {
    sing::Worksheet w;
    w.addColumn(sing::ColumnRole::X, "E", "V").data = {1, 2, 3};
    w.addColumn(sing::ColumnRole::Y, "I", "µA").data = {2, 4, 6};
    w.addColumn(sing::ColumnRole::Y, "area", "cm^2").data = {0.5};
    auto run = [&](const char* f) {
        sing::Worksheet k = w;
        k.addColumn().formula = f;
        k.recalc();
        return k.columns.back();
    };
    sing::Column c = run("B/C(1)");
    CHECK(c.formulaError.empty() && c.data == (std::vector<double>{4, 8, 12}));
    EQ(c.unit, "µA/cm^2");
    CHECK(run("B/area(1)").data == (std::vector<double>{4, 8, 12}));
    CHECK(run("B - B(1)").data == (std::vector<double>{0, 2, 4}));
    CHECK(run("B(i)").data == (std::vector<double>{2, 4, 6}));
    c = run("B(i+1)");
    CHECK(c.data.size() == 3 && c.data[0] == 4 && std::isnan(c.data[2]));
    CHECK(!run("B/C(2)").formulaError.empty());    // empty cell
    CHECK(!run("B/C(1.5)").formulaError.empty());  // not a row
    CHECK(!run("foo(1)").formulaError.empty());
    CHECK(!run("D(1)").formulaError.empty());      // itself
    // a cell of a column with a formula to its right: calculated first
    w.addColumn().formula = "B/E2(1)";
    w.addColumn(sing::ColumnRole::Y, "E2").formula = "A*2";
    w.recalc();
    CHECK(w.columns[3].formulaError.empty() && w.columns[3].data.size() == 3 && w.columns[3].data[2] == 3);
    // names that are functions stay functions
    w.columns[1].longName = "mean";
    CHECK(run("mean(A)").data[0] == 2);
}

// $name: the project's constants, from their sheet.
static void testConstants() {
    sing::Worksheet k;
    k.addColumn(sing::ColumnRole::Label).kind = sing::ColumnKind::Text;
    k.addColumn();
    k.addColumn(sing::ColumnRole::Label).kind = sing::ColumnKind::Text;
    k.columns[0].text = {"area", "2x", "n", "n", "vuota", "male", ""};
    k.columns[1].data = {0.5, 1, 1, 2, sing::kNaN, 3, 7};
    k.columns[2].text = {"cm^2", "", "", "", "", "boh!"};
    auto t = std::make_shared<sing::ConstantTable>(sing::readConstants(k));
    CHECK(t->size() == 7 && (*t)[0].error.empty());
    for (size_t r = 1; r < 7; ++r) CHECK(!(*t)[r].error.empty());
    CHECK((*t)[4].badColumn == 1 && (*t)[5].badColumn == 2 && (*t)[6].badColumn == 0);
    // names of columns and of the built-in constants
    sing::Worksheet r = k;
    r.columns[0].text = {"A", "AB", "pi", "pigreco", "e", "c_F", "i", "a", "Ab", "T0", "PI2"};
    r.columns[1].data.assign(11, 1.0);
    r.columns[2].text.clear();
    const sing::ConstantTable names = sing::readConstants(r, {"A", "AB", "B"});
    CHECK(names[0].conflict && names[2].conflict && !names[7].conflict);
    CHECK(sing::readConstants(r)[0].error.empty());  // capital letters are fine when no column has them
    for (size_t n = 0; n < names.size(); ++n) CHECK(names[n].error.empty() == (n >= 7) && (n >= 7 || names[n].badColumn == 0));
    // a complex constant
    r.columns[0].text = {"z"};
    r.columns[1].setNumberText(0, "3+4i");
    CHECK(sing::readConstants(r)[0].error.empty() && sing::readConstants(r)[0].text == "3+4i");
    sing::Worksheet w;
    w.constants = std::make_shared<sing::ConstantTable>(sing::readConstants(r));
    w.addColumn(sing::ColumnRole::X).data = {2};
    w.addColumn().formula = "A*$z";
    w.recalc();
    EQ(w.columns[1].numberText(0, true), "6+8i");
    w = sing::Worksheet();
    w.constants = t;
    w.addColumn(sing::ColumnRole::X, "I", "µA").data = {1, 2};
    auto run = [&](const char* f) {
        sing::Worksheet c = w;
        c.addColumn().formula = f;
        c.recalc();
        return c.columns.back();
    };
    sing::Column c = run("A/$area");
    CHECK(c.formulaError.empty() && c.data == (std::vector<double>{2, 4}));
    EQ(c.unit, "µA/cm^2");
    CHECK(run("$area*2").data.size() == 2);
    for (const char* f : {"A*$n", "A*$vuota", "A*$male", "A*$niente", "A*$", "A*$2x"}) CHECK(!run(f).formulaError.empty());
    CHECK(sing::stats::formulaParameters("a*x + $area") == (std::vector<std::string>{"a"}));
}

// 16/32/64/128 bits, float and signed integer.
static void testFormats() {
    using sing::NumberType;
    auto fit = [](const char* t, NumberType ty, int bits) {
        sing::Quad q;
        sing::parseQuad(t, q);
        const bool ok = sing::fitNumber(q, ty, bits);
        return ok ? sing::formatQuad(q) : std::string("out");
    };
    EQ(fit("0.1", NumberType::Float, 16), "0.0999755859375");
    EQ(fit("65504", NumberType::Float, 16), "65504");
    EQ(fit("65520", NumberType::Float, 16), "out");
    EQ(fit("2049", NumberType::Float, 16), "2048");  // tie to even
    EQ(fit("2051", NumberType::Float, 16), "2052");
    EQ(fit("1e-9", NumberType::Float, 16), "0");
    EQ(fit("16777217", NumberType::Float, 32), "16777216");
    EQ(fit("1e39", NumberType::Float, 32), "out");
    EQ(fit("-2.5", NumberType::Integer, 16), "-3");
    EQ(fit("32768", NumberType::Integer, 16), "out");
    EQ(fit("-32768", NumberType::Integer, 16), "-32768");
    EQ(fit("9223372036854775807", NumberType::Integer, 64), "9223372036854775807");
    EQ(fit("9223372036854775808", NumberType::Integer, 64), "out");
    sing::Worksheet w;
    w.addColumn(sing::ColumnRole::X, "A", "mV").data = {1, 2, 3};
    auto run = [&](const char* f, NumberType t, int bits, const char* unit = "") {
        sing::Worksheet k = w;
        sing::Column& c = k.addColumn();
        c.formula = f;
        c.unit = unit;
        c.unitAuto = c.unit.empty();
        c.type = t;
        c.bits = bits;
        k.recalc();
        if (!k.columns.back().formulaError.empty()) return k.columns.back().formulaError;
        return k.columns.back().numberText(0, true);
    };
    EQ(run("A/3[mV]", NumberType::Float, 128), "0.3333333333333333333333333333333");
    EQ(run("A/3[mV]", NumberType::Float, 64), "0.3333333333333333");
    EQ(run("A/3[mV]", NumberType::Float, 32), "0.33333334");
    EQ(run("pi", NumberType::Float, 128), "3.14159265358979323846264338328");
    EQ(run("pigreco - pi", NumberType::Float, 128), "0");
    EQ(run("A", NumberType::Float, 128, "V"), "0.001");
    EQ(run("0.1 + 0.2", NumberType::Float, 128), "0.3");
    EQ(run("9007199254740993 + 0*i", NumberType::Integer, 64), "9007199254740993");
    EQ(run("sqrt(2)^2 - 2 < 1e-30", NumberType::Float, 128), "1");
    EQ(run("40000*i", NumberType::Integer, 16), "");
    // narrower: rounded and counted; wide data kept in two halves
    sing::Column c;
    c.setFormat(NumberType::Float, 128);
    CHECK(c.setNumberText(0, "0.1") && c.setNumberText(1, "70000") && c.setNumberText(2, "2"));
    EQ(c.numberText(0, true), "0.1");
    sing::Column d = c;
    auto f = d.setFormat(NumberType::Float, 16);
    CHECK(f.changed == 1 && f.lost == 1 && d.lo.empty());
    EQ(d.numberText(0, true), "0.1");  // shortest text of the same draft number
    c.eraseRow(1);
    c.insertRow(0);
    CHECK(c.numberText(0, true).empty() && c.numberText(1, true) == "0.1" && c.data.size() == c.lo.size());
    // rows left out follow their numbers
    sing::Column m;
    m.data = {1, 2, 3, 4, 5};
    m.setMasked(1, true);
    m.setMasked(3, true);
    CHECK(std::isnan(m.kept()[1]) && m.kept()[2] == 3 && m.data[1] == 2);
    m.insertRow(0);
    CHECK((m.masked == std::set<size_t>{2, 4}));
    m.eraseRow(2);
    CHECK((m.masked == std::set<size_t>{3}) && m.data[3] == 4);
    m.clearCell(3);
    CHECK(m.masked.empty());
    m.setMasked(4, true);
    m.clearCell(4);
    m.setMasked(4, true);
    m.trim();
    CHECK(m.masked.empty() && m.data.size() == 3);
}

// Division by zero, NaN and complex numbers stay in the column, marked.
static void testNotNumbers() {
    using sing::Mark;
    sing::Worksheet w;
    w.addColumn(sing::ColumnRole::X).data = {-4, 0, 4, sing::kNaN};
    auto run = [&](const char* f, int bits = 64) {
        sing::Worksheet k = w;
        k.addColumn().formula = f;
        k.columns.back().bits = bits;
        k.recalc();
        sing::Column& c = k.columns.back();
        std::string s = c.formulaError;
        for (size_t r = 0; r < c.data.size(); ++r) s += (r ? "|" : "") + c.numberText(r, false);
        return s;
    };
    EQ(run("sqrt(A)"), "2i|0|2|");
    EQ(run("sqrt(A)^2"), "-4|0|4|");
    EQ(run("1/A"), "-0.25|DIV/0|0.25|");
    EQ(run("1/A + 1"), "0.75|DIV/0|1.25|");
    EQ(run("0*A/A"), "0|DIV/0|0|");
    EQ(run("ln(A)"), "1.386294361+3.141592654i|-inf|1.386294361|");
    EQ(run("exp(ln(A))"), "-4|0|4|");
    EQ(run("log10(A)"), "0.6020599913+1.364376354i|-inf|0.6020599913|");
    EQ(run("log(A)", 128), "0.6020599913+1.364376354i|-inf|0.6020599913|");
    EQ(run("(2*A)^(1/3)"), "1+1.732050808i|0|2|");
    EQ(run("asin(A/2)"), "-1.570796327+1.316957897i|0|1.570796327-1.316957897i|");
    EQ(run("acos(A/2)"), "3.141592654-1.316957897i|1.570796327|1.316957897i|");
    EQ(run("gamma(A)"), "NaN|" + std::string(run("gamma(0*i)").substr(0, run("gamma(0*i)").find('|'))) + "|6|");
    EQ(run("sqrt(A) > 1"), "NaN|0|1|");
    EQ(run("abs(sqrt(A) + 1)"), "2.236067977|1|3|");
    EQ(run("im(sqrt(A))"), "2|0|0|");
    EQ(run("conj(sqrt(A))"), "-2i|0|2|");
    EQ(run("if(A < 0, 3+4i, A)"), "3+4i|0|4|");
    EQ(run("(1+2i)*(3-1i) + 0*A"), "5+5i|5+5i|5+5i|");
    EQ(run("sum(sqrt(A))").substr(0, 2), "2|");
    EQ(run("cumsum(1/A)"), "-0.25|DIV/0|0|");
    CHECK(run("2iA").find("Sintassi") != std::string::npos);
    // skipped by whoever wants numbers; units and formulas that go on
    w.addColumn().formula = "sqrt(A)";
    w.recalc();
    const sing::Column& c = w.columns[1];
    CHECK(std::isnan(c.data[0]) && sing::markOf(c.data[0]) == Mark::Complex && sing::isEmptyCell(c.data[3]));
    EQ(run("B*B"), "-4|0|4|");
    EQ(run("B(1)*1i"), "-2|-2|-2|-2");
    // typed
    sing::Column t;
    for (const char* s : {"3+4i", "-2.5i", "1i", "i", "1e-3-2e+1j", "NaN", "DIV/0", "5"}) CHECK(t.setNumberText(t.data.size(), s));
    std::string all;
    for (size_t r = 0; r < t.data.size(); ++r) all += t.numberText(r, true) + "|";
    EQ(all, "3+4i|-2.5i|i|i|0.001-20i|NaN|DIV/0|5|");
    CHECK(!t.setNumberText(0, "ciao") && !t.setNumberText(0, "3+i4") && !t.setNumberText(0, ""));
    t.eraseRow(0);
    EQ(t.numberText(0, true), "-2.5i");
}

// Constants calculated from others, with their units.
static void testConstantFormulas() {
    sing::Worksheet k;
    k.addColumn(sing::ColumnRole::Label).kind = sing::ColumnKind::Text;
    k.addColumn();
    k.addColumn(sing::ColumnRole::Label).kind = sing::ColumnKind::Text;
    auto add = [&](const char* name, const char* value, const char* unit = "") {
        const size_t r = k.columns[0].text.size();
        k.columns[0].setText(r, name);
        k.columns[2].setText(r, unit);
        if (!k.columns[1].setNumberText(r, value)) k.columns[1].setCellFormula(r, value);
    };
    add("vt", "c_R*$T0/c_F", "mV");  // before the constant it uses
    add("T0", "298.15", "K");
    add("rt", "c_R*$T0");
    add("doppio", "2*$rt");
    add("giro", "2*pi");
    add("l", "5", "mm");
    add("area", "$l^2", "cm^2");
    add("somma", "$l + 1[cm]");
    add("male", "$l + $T0");
    add("dopo", "2*$male");
    add("circ1", "$circ2");
    add("circ2", "$circ1");
    add("sbagliata", "$l", "s");
    add("zero", "1/0");
    add("vettore", "i*2");
    add("niente", "$boh");
    const sing::ConstantTable t = sing::readConstants(k);
    auto get = [&](const std::string& n) -> const sing::UserConstant& {
        for (const auto& c : t)
            if (c.name == n) return c;
        return t[0];
    };
    CHECK(get("vt").error.empty());
    NEAR(get("vt").value, 25.6926, 1e-4);
    NEAR(get("rt").value, 2478.957, 1e-3);
    EQ(get("rt").unit, "J/mol");
    CHECK(get("rt").unitAuto && !get("vt").unitAuto);
    NEAR(get("doppio").value, 4957.914, 1e-3);
    EQ(get("doppio").unit, "J/mol");
    EQ(get("giro").unit, "");
    NEAR(get("area").value, 0.25, 1e-12);
    NEAR(get("somma").value, 15, 1e-12);
    EQ(get("somma").unit, "mm");
    CHECK(get("male").error.find("incompatibili") != std::string::npos && get("male").badColumn == 1);
    for (const char* n : {"dopo", "circ1", "circ2", "sbagliata", "zero", "vettore", "niente"}) CHECK(!get(n).error.empty());
    CHECK(get("sbagliata").badColumn == 2);
    // the value is in the sheet too, and all the digits go on in 128 bits
    NEAR(k.columns[1].value(2), 2478.957, 1e-3);
    sing::Worksheet w;
    w.constants = std::make_shared<sing::ConstantTable>(t);
    w.addColumn(sing::ColumnRole::X).data = {1};
    w.addColumn().formula = "A*$giro - 2*pi";
    w.columns[1].bits = 128;
    w.recalc();
    EQ(w.columns[1].numberText(0, true), "0");
    // the same rule in the columns: different quantities do not add up
    for (const char* f : {"$l + $T0", "to(A, \"mV\") + 1[A]", "$l - $rt"}) {
        w.columns[1].formula = f;
        w.recalc();
        CHECK(w.columns[1].formulaError.find("incompatibili") != std::string::npos);
    }
    k.columns[1].eraseRow(0);
    EQ(k.columns[1].cellFormula(1), "c_R*$T0");
}

// Formulas follow the columns and constants that change name.
static void testRenames() {
    sing::Worksheet w;
    w.addColumn(sing::ColumnRole::X, "potenziale", "V").data = {1, 2};
    w.addColumn(sing::ColumnRole::Y, "I", "A").data = {3, 4};
    for (const char* f : {"A*B + A(1)*2[A]", "potenziale*2", "col(\"potenziale\") + col('A')", "to(A, \"mV\")", "$A*A", "i*A", "exp(A/1[V])"})
        w.addColumn().formula = f;
    auto rename = [&](size_t c, const char* n, const char* l) {
        sing::Worksheet k = w;
        k.columns[c].name = n;
        k.columns[c].longName = l;
        sing::followColumnNames(w, k);
        return k;
    };
    sing::Worksheet k = rename(0, "a", "potenziale");
    EQ(k.columns[2].formula, "a*B + a(1)*2[A]");  // not the ampere
    EQ(k.columns[3].formula, "potenziale*2");
    EQ(k.columns[4].formula, "col(\"potenziale\") + col('a')");
    EQ(k.columns[5].formula, "to(a, \"mV\")");
    EQ(k.columns[6].formula, "$A*a");
    EQ(k.columns[7].formula, "i*a");
    k = rename(0, "A", "E di cella");
    EQ(k.columns[3].formula, "A*2");  // two words: the short name
    EQ(k.columns[4].formula, "col(\"E di cella\") + col('A')");
    k = rename(0, "A", "tensione");
    EQ(k.columns[3].formula, "tensione*2");
    // a formula typed together with the new name
    k = w;
    k.columns[0].name = "x1";
    k.columns[2].formula = "x1*B + A";
    CHECK(sing::followColumnNames(w, k) == 6);
    EQ(k.columns[2].formula, "x1*B + x1");
    // a new column with the name another one was called by
    w.columns[1].longName = "corr";
    w.columns[3].formula = "corr*2";
    k = w;
    k.addColumn().name = "corr";
    sing::followColumnNames(w, k);
    EQ(k.columns[3].formula, "B*2");
    EQ(sing::followConstantNames("$area*A/$area2 + area", {{"area", "S"}}), "$S*A/$area2 + area");
    // new columns keep off the names of the constants
    sing::Worksheet n;
    n.constants = std::make_shared<sing::ConstantTable>(sing::ConstantTable{{"A"}, {"C"}});
    n.addColumn();
    n.addColumn();
    EQ(n.columns[0].name, "B");
    EQ(n.columns[1].name, "D");
}

// Sheets made of formulas only: seq() makes the rows, the others fill them.
static void testRows() {
    sing::Worksheet w;
    auto add = [&](const char* f) { w.addColumn().formula = f; };
    add("rnd()*1[A]");               // A, before the column that makes the rows
    add("seq(0, 10, 0.10)*1[s]");    // B
    add("rnd()*1[A]");               // C
    add("i");                        // D
    add("5");                        // E
    add("E*D");                      // F, of columns that waited
    add("mean(B)");                  // G
    add("grnd()");                   // H
    add("nrows()");                  // I
    w.recalc();
    for (const sing::Column& c : w.columns) CHECK(c.formulaError.empty() && c.data.size() == 101);
    CHECK(w.columns[5].data[100] == 505 && w.columns[8].data[0] == 101);
    CHECK(w.columns[0].data != w.columns[2].data);
    for (double x : w.columns[0].data) CHECK(x >= 0 && x < 1);
    const std::vector<double> before = w.columns[2].data;
    w.recalc();
    CHECK(w.columns[2].data == before);  // the same numbers when recalculated
    sing::Worksheet e;
    e.addColumn().formula = "5";
    e.recalc();
    CHECK(e.columns[0].data.size() == 1);
}

// In the constants sheet the $ may be left out.
static void testBareConstants() {
    sing::Worksheet k;
    k.addColumn(sing::ColumnRole::Label).kind = sing::ColumnKind::Text;
    k.addColumn();
    k.addColumn(sing::ColumnRole::Label).kind = sing::ColumnKind::Text;
    k.columns[0].setText(0, "k");
    k.columns[1].setCellFormula(0, "c_F/N + 0[A]*0[h/mol]");
    sing::readConstants(k);
    EQ(k.columns[1].cellFormula(0), "c_F/N + 0[A]*0[h/mol]");  // no N yet
    k.columns[0].setText(1, "N");
    k.columns[1].setNumberText(1, "6.02214076e23");
    k.columns[0].setText(2, "A");
    k.columns[1].setCellFormula(2, "2*N + 0*pi");
    auto t = std::make_shared<sing::ConstantTable>(sing::readConstants(k));
    EQ(k.columns[1].cellFormula(0), "c_F/$N + 0[A]*0[h/mol]");  // the ampere is not the constant A
    EQ(k.columns[1].cellFormula(2), "2*$N + 0*pi");
    CHECK((*t)[0].error.empty() && std::fabs((*t)[0].value / 1.602176634e-19 - 1) < 1e-8);
    CHECK((*t)[2].value == 2 * 6.02214076e23);
    // in the other sheets a bare name is a column: the message says what to write
    sing::Worksheet w;
    w.constants = t;
    w.addColumn().formula = "2*N";
    w.recalc();
    CHECK(w.columns[0].formulaError.find("$N") != std::string::npos);
}

static void testChromatography() {
    namespace ch = sing::chrom;
    auto near = [](double a, double b, double rel) { return std::fabs(a - b) <= rel * std::fabs(b); };
    // the tailed peak has unit area and tends to a Gaussian without tail
    double sum = 0;
    for (int i = 0; i < 60000; ++i) sum += ch::emg(-5 + i * 1e-3, 1, 0.3, 1.7) * 1e-3;
    CHECK(near(sum, 1, 1e-6));
    CHECK(near(ch::emg(1.2, 1, 0.3, 1e-6), std::exp(-0.5 * 4.0 / 9) / (0.3 * std::sqrt(2 * 3.14159265358979323846)), 1e-4));

    std::vector<double> x, y;
    auto gauss = [](double t, double a, double m, double s) { return a * std::exp(-0.5 * (t - m) * (t - m) / s / s) / (s * std::sqrt(2 * 3.14159265358979323846)); };
    for (int i = 0; i <= 6000; ++i) {
        const double t = i * 0.002;
        x.push_back(t);
        y.push_back(1 + 0.05 * t + gauss(t, 4, 2, 0.05) + 6 * ch::emg(t, 4.9, 0.05, 0.12) + gauss(t, 3, 8, 0.08) + gauss(t, 2, 8.25, 0.08) -
                    gauss(t, 1, 10.5, 0.06));
    }
    // one peak on a sloping baseline, by points
    ch::ZoneResult r = ch::analyse(x, y, {{1.6, 2.4}, {}}, ch::Method::Integration);
    CHECK(r.peaks.size() == 1 && near(r.peaks[0].area, 4, 1e-5) && near(r.peaks[0].time, 2, 1e-4));
    CHECK(near(*r.peaks[0].fwhm, 2.35482 * 0.05, 1e-3) && near(*r.peaks[0].asymmetry, 1, 2e-2));
    CHECK(near(r.peaks[0].height, 4 / (0.05 * std::sqrt(2 * 3.14159265358979323846)), 1e-3));
    r = ch::analyse(x, y, {{1.6, 2.4}, {}}, ch::Method::Gaussian);
    CHECK(near(r.peaks[0].area, 4, 1e-5) && r.r2 > 0.99999);
    // a tail
    r = ch::analyse(x, y, {{4.5, 6.9}, {}}, ch::Method::Emg);
    CHECK(near(r.peaks[0].area, 6, 2e-3) && *r.peaks[0].asymmetry > 1.8);
    // a negative peak
    for (ch::Method m : {ch::Method::Integration, ch::Method::Gaussian, ch::Method::Emg}) {
        r = ch::analyse(x, y, {{10, 11}, {}}, m);
        CHECK(near(r.peaks[0].area, -1, 5e-3) && r.peaks[0].height < 0 && r.peaks[0].fwhm.has_value());
    }
    // overlapped: whole, divided at the valley, fitted (tops clicked not exactly)
    const ch::Zone both{{7.5, 8.8}, {8.27, 7.98}};
    CHECK(near(ch::analyse(x, y, {{7.5, 8.8}, {}}, ch::Method::Integration).peaks[0].area, 5, 1e-4));
    r = ch::analyse(x, y, both, ch::Method::Integration);
    CHECK(r.peaks.size() == 2 && near(r.peaks[0].area + r.peaks[1].area, 5, 1e-4) && r.peaks[0].time < r.peaks[1].time);
    r = ch::analyse(x, y, both, ch::Method::Gaussian);
    CHECK(near(r.peaks[0].area, 3, 1e-4) && near(r.peaks[1].area, 2, 1e-4) && near(r.peaks[1].time, 8.25, 1e-4));
    CHECK(near(*ch::resolution(r.peaks[0], r.peaks[1]), 1.18 * 0.25 / (2 * 2.35482 * 0.08), 1e-3));
    r = ch::analyse(x, y, both, ch::Method::Emg);
    CHECK(near(r.peaks[0].area, 3, 2e-2) && near(r.peaks[1].area, 2, 2e-2));
    // with noise (1 % of the top), a shoulder without its own maximum, clicks 0.03 off
    std::mt19937 rng(7);
    std::normal_distribution<double> noise(0, 0.15);
    std::vector<double> yn = y;
    for (size_t i = 0; i < x.size(); ++i) yn[i] += noise(rng) + gauss(x[i], 1.5, 8.42, 0.08);
    r = ch::analyse(x, yn, {{7.5, 8.95}, {8.01, 8.22, 8.45}}, ch::Method::Gaussian);
    CHECK(r.peaks.size() == 3 && near(r.peaks[0].area, 3, 0.03) && near(r.peaks[1].area, 2, 0.05) && near(r.peaks[2].area, 1.5, 0.05));
    CHECK(r.peaks[1].seArea > 0 && r.peaks[1].seArea < 0.1);
    r = ch::analyse(x, yn, {{4.5, 6.9}, {}}, ch::Method::Emg);
    CHECK(near(r.peaks[0].area, 6, 0.02));
    CHECK(near(ch::analyse(x, yn, {{4.5, 6.9}, {}}, ch::Method::Integration).peaks[0].area, 6, 0.06));
    bool thrown = false;
    try { ch::analyse(x, y, {{3, 3.0001}, {}}, ch::Method::Integration); } catch (const std::invalid_argument&) { thrown = true; }
    CHECK(thrown);

    // calibration: area in mV·s, chromatogram in V and min
    ch::Calibration c;
    c.timeUnit = "s";
    auto add = [&](const char* n, double t, double w, double m, double q, const char* su, const char* cu) {
        ch::Compound k;
        k.name = n; k.time = t; k.window = w; k.slope = m; k.intercept = q; k.signalUnit = su; k.concUnit = cu;
        c.compounds.push_back(k);
    };
    add("H2", 120, 5, 2, 10, "mV·s", "ppm");
    add("CO", 122, 5, 1, 0, "mV·s", "%");
    add("CH4", 300, 5, 4, 0, "V·min", "ppm");
    const sing::Unit min = sing::parseUnit("min").unit, volt = sing::parseUnit("V").unit;
    std::vector<ch::Peak> p(3);
    p[0].time = 2.0; p[0].area = 0.01;             // 600 mV·s
    p[1].time = 5.01; p[1].area = 0.004; p[1].seArea = 0.0004;
    p[2].time = 9; p[2].area = 1;
    auto q = ch::quantify(p, min, volt, c, {});
    CHECK(q[0].compound == 0 && near(q[0].conc, 295, 1e-9));
    CHECK(q[1].compound == 2 && near(q[1].conc, 0.001, 1e-9) && near(q[1].seConc, 1e-4, 1e-9));
    CHECK(q[2].compound == -1 && std::isnan(q[2].conc));
    q = ch::quantify(p, min, volt, c, {1, ch::kNobody, 0});  // chosen by hand
    CHECK(q[0].compound == 1 && near(q[0].conc, 600, 1e-9) && q[1].compound == -1 && q[2].compound == 0);
    c.compounds[0].cMax = 200;
    CHECK(ch::quantify(p, min, volt, c, {})[0].outside);
    CHECK(!ch::quantify(p, min, sing::parseUnit("A").unit, c, {})[0].error.empty());  // C is not mV·s
    c.inverse = true;
    CHECK(near(ch::quantify(p, min, volt, c, {})[0].conc, 1210, 1e-9));
    c.inverse = false;
    CHECK(!ch::check(c, ch::Compound{}).empty() && ch::check(c, c.compounds[0]).empty());

    // the line from the standards
    ch::Calibration form;
    ch::Compound std3;
    std3.standards = {{10, 21}, {20, 41}, {30, 61}};
    auto fit = ch::fitLine(form, std3);
    CHECK(near(std3.slope, 2, 1e-12) && near(std3.intercept, 1, 1e-9) && std3.cMin == 10 && std3.cMax == 30 && near(fit.r2, 1, 1e-12));
    form.inverse = true;
    ch::fitLine(form, std3);
    CHECK(near(std3.slope, 0.5, 1e-12) && near(std3.intercept, -0.5, 1e-9));
    form.inverse = false;
    std3.throughZero = true;
    ch::fitLine(form, std3);  // sum xy / sum xx
    CHECK(near(std3.slope, 2860.0 / 1400, 1e-12) && std3.intercept == 0 && std3.seIntercept == 0 && std3.seSlope > 0);
    std3.standards = {{20, 50}};
    ch::fitLine(form, std3);
    CHECK(near(std3.slope, 2.5, 1e-12) && std3.seSlope == 0 && std3.cMin == 0 && std3.cMax == 20);
    std3.throughZero = false;
    for (const auto& bad : std::vector<std::vector<ch::Standard>>{{}, {{1, 2}}, {{1, 2}, {1, 3}}, {{1, 2}, {2, 2}}}) {
        std3.standards = bad;
        bool thrown = false;
        try { ch::fitLine(form, std3); } catch (const std::invalid_argument&) { thrown = true; }
        CHECK(thrown && near(std3.slope, 2.5, 1e-12));
    }

    {   // absorbance
        const auto m = sing::parseUnit("mAU*s"), u = sing::parseUnit("AU*min");
        CHECK(m.ok && u.ok && m.unit.compatible(u.unit) && near(sing::convertValue(60000, m.unit, u.unit), 1, 1e-12) && m.unit.pretty() == "mAU·s");
        CHECK(sing::parseUnit("Au").ok == false && sing::parseUnit("A").unit.dim == sing::parseUnit("C/s").unit.dim);
    }
    // weighted lines, against the closed formulas; the limits of ICH Q2
    {
        ch::Calibration c2;
        ch::Compound k;
        const std::vector<double> X = {1, 2, 5, 10, 50, 100}, Y = {2.3, 4.2, 10.9, 20.4, 104, 197};
        for (size_t i = 0; i < X.size(); ++i) k.standards.push_back({X[i], Y[i]});
        auto lf = ch::fitLine(c2, k);
        CHECK(near(k.lod, 3.3 * lf.sigma / k.slope, 1e-12) && near(k.loq, 10 * lf.sigma / k.slope, 1e-12));
        k.noise = ch::Noise::Intercept;
        k.weight = ch::Weight::InvConc;
        lf = ch::fitLine(c2, k);
        CHECK(near(k.slope, 2.004067197170645, 1e-10) && near(k.intercept, 0.35278514588859, 1e-9) && near(k.seSlope, 0.02754758051780, 1e-9) &&
              near(k.lod, 3.3 * 0.26394446377340 / 2.004067197170645, 1e-9) && ch::limitsProblem(k, lf).empty());
        k.weight = ch::Weight::InvConc2;
        lf = ch::fitLine(c2, k);
        CHECK(near(k.slope, 2.0348568734424464, 1e-10) && near(k.seIntercept, 0.08083451139127, 1e-9));
        CHECK(near(ch::backError(c2, k.standards[0], lf), (2.3 - k.intercept) / k.slope - 1, 1e-12));
        k.noise = ch::Noise::Residuals;  // not one number along a weighted line
        lf = ch::fitLine(c2, k);
        CHECK(std::isnan(k.lod) && !ch::limitsProblem(k, lf).empty());
        k.noise = ch::Noise::Blank;
        k.blankSd = 0.1;
        ch::fitLine(c2, k);
        CHECK(near(k.lod, 0.33 / k.slope, 1e-12));
        const double lod = k.lod;
        c2.inverse = true;  // the other way: the same limits, nearly
        k.weight = ch::Weight::None;
        ch::fitLine(c2, k);
        CHECK(near(k.lod, lod, 0.05));
        c2.inverse = false;
        k.noise = ch::Noise::ByHand;
        k.lod = 7;
        ch::fitLine(c2, k);
        CHECK(k.lod == 7);
        k.standards.push_back({0, 0.1});
        for (auto weight : {ch::Weight::InvConc, ch::Weight::InvConc2}) {
            k.weight = weight;
            bool thrown = false;
            try { ch::fitLine(c2, k); } catch (const std::invalid_argument&) { thrown = true; }
            CHECK(thrown);
        }
        k.weight = ch::Weight::InvSignal;
        ch::fitLine(c2, k);
        CHECK(near(k.slope, 2, 0.03));
    }
    // internal standard: what is lost at the injection does not matter
    {
        ch::Calibration c2;
        c2.internal = "IS";
        c2.internalConc = 10;
        ch::Compound a2, is;
        a2.name = "A"; a2.time = 2; a2.concUnit = "ppm"; a2.signalUnit = "mV*min";
        is.name = "IS"; is.time = 4; is.concUnit = "mg/L"; is.signalUnit = "mV*min";
        for (double conc : {5.0, 10.0, 20.0, 40.0}) {
            const double lost = conc == 10 ? 0.5 : conc == 40 ? 1.3 : 1;
            a2.standards.push_back({conc, 3 * conc * lost, 2 * 10 * lost});
        }
        a2.standards.push_back({40, 120, 40, 20});  // more of it in this one
        c2.compounds = {a2, is};
        ch::fitLine(c2, c2.compounds[0]);
        const auto& A = c2.compounds[0];
        CHECK(near(A.slope, 1.5, 1e-12) && std::fabs(A.intercept) < 1e-12 && near(A.cMin, 5, 1e-12) && near(A.cMax, 40, 1e-12));
        CHECK(ch::check(c2, A).empty() && ch::check(c2, c2.compounds[1]).empty());
        const auto mn = sing::parseUnit("min").unit, mv = sing::parseUnit("mV").unit;
        std::vector<ch::Peak> pk(2);
        pk[0].time = 2; pk[0].area = 45 * 0.7; pk[0].seArea = 0.045 * 0.7;
        pk[1].time = 4; pk[1].area = 20 * 0.7;
        auto r = ch::quantify(pk, mn, mv, c2, {});
        CHECK(near(r[0].conc, 15, 1e-9) && r[0].seConc >= 0.0149 && r[1].internal && r[1].conc == 10 && !r[0].outside);
        r = ch::quantify(pk, mn, mv, c2, {}, 40);  // four times the standard: four times the concentration, the same place on the line
        CHECK(near(r[0].conc, 60, 1e-9) && !r[0].outside && r[1].conc == 40);
        CHECK(!ch::quantify(pk, mn, mv, c2, {}, -1)[0].error.empty());
        c2.compounds[0].lod = 16;
        c2.compounds[0].loq = 50;
        CHECK(ch::quantify(pk, mn, mv, c2, {})[0].level == ch::Quantity::BelowLod);
        c2.compounds[0].lod = 1;
        CHECK(ch::quantify(pk, mn, mv, c2, {}, 40)[0].level == ch::Quantity::BelowLoq);
        c2.compounds[0].concUnit = c2.compounds[1].concUnit = "ppm";
        const auto fr = ch::moleFractions(ch::quantify(pk, mn, mv, c2, {}), c2, ch::Technique::Gas);
        CHECK(near(fr[0], 1, 1e-12) && std::isnan(fr[1]));
        pk.pop_back();  // no peak of it
        CHECK(!ch::quantify(pk, mn, mv, c2, {})[0].error.empty() && std::isnan(ch::quantify(pk, mn, mv, c2, {})[0].conc));
        c2.compounds[0].standards[1].isSignal = ch::kNone;
        CHECK(!ch::check(c2, c2.compounds[0]).empty());
        c2.internal = "X";
        CHECK(!ch::check(c2, c2.compounds[0]).empty());
    }

    // fractions: methanol and water, 1 mol/L and 18.015 g/L (1 mol/L)
    ch::Calibration l;
    ch::Compound a, b;
    a.name = "CH3OH"; a.concUnit = "mol/L";
    b.name = "H2O"; b.concUnit = "g/L"; b.molarMass = 18.015;
    l.compounds = {a, b};
    std::vector<ch::Quantity> z(3);
    z[0].compound = 0; z[0].conc = 1;
    z[1].compound = 1; z[1].conc = 54.045;
    auto f = ch::moleFractions(z, l, ch::Technique::Liquid);
    CHECK(near(f[0], 0.25, 1e-9) && near(f[1], 0.75, 1e-9) && std::isnan(f[2]));
    std::string err;
    l.compounds[1].molarMass = ch::kNone;
    CHECK(std::isnan(ch::moleFractions(z, l, ch::Technique::Liquid, &err)[0]) && err.find("H2O") != std::string::npos);
    l.compounds[1].concUnit = "ppm";
    err.clear();
    CHECK(std::isnan(ch::moleFractions(z, l, ch::Technique::Gas, &err)[0]) && !err.empty());
    // % and ppm together: moles in GC, mass in LC
    l.compounds[0].concUnit = "%";
    z[0].conc = 0.3;
    z[1].conc = 1000;
    CHECK(near(ch::moleFractions(z, l, ch::Technique::Gas)[0], 0.75, 1e-9));
    l.compounds[0].molarMass = 30;
    l.compounds[1].molarMass = 10;
    CHECK(near(ch::moleFractions(z, l, ch::Technique::Liquid)[0], 0.5, 1e-9));
    // volumes: on their sum or on the volume injected; moles for gases only
    err.clear();
    CHECK(std::isnan(ch::volumeFractions(z, l, ch::kNone, &err)[0]) && err.find("CH3OH") != std::string::npos);
    l.compounds[0].concUnit = "uL";
    l.compounds[1].concUnit = "mL";
    z[0].conc = 30;
    z[1].conc = 0.09;
    f = ch::volumeFractions(z, l);
    CHECK(near(f[0], 0.25, 1e-9) && near(f[1], 0.75, 1e-9) && std::isnan(f[2]));
    f = ch::volumeFractions(z, l, 500e-9);
    CHECK(near(f[0], 0.06, 1e-9) && near(f[1], 0.18, 1e-9));
    CHECK(near(ch::moleFractions(z, l, ch::Technique::Gas)[0], 0.25, 1e-9));
    CHECK(std::isnan(ch::moleFractions(z, l, ch::Technique::Liquid)[0]));
}

static void testTables() {
    using namespace sing;
    auto put = [](Worksheet& w, const char* name, const char* unit, std::vector<double> v) -> Column& {
        Column& c = w.addColumn(ColumnRole::Y, name, unit);
        c.unitAuto = false;
        c.data = std::move(v);
        return c;
    };
    auto words = [](Worksheet& w, const char* name, std::vector<std::string> v) -> Column& {
        Column& c = w.addColumn(ColumnRole::Label, name);
        c.kind = ColumnKind::Text;
        c.text = std::move(v);
        return c;
    };
    // filters
    Worksheet w;
    put(w, "I", "A", {1, 2, 3, kNaN, 5});
    words(w, "Cella", {"C10", "c2", "Vuota", "C2", ""});
    w.addColumn().formula = "A*2";
    auto out = [&](Filter::Op op, double a, double b = 0) {
        w.columns[0].filter = Filter{op, a, b, {}, {}};
        w.recalc();
        std::string s;
        for (size_t r = 0; r < 5; ++r) s += w.columns[2].isOut(r) ? '-' : 'o';
        return s;
    };
    EQ(out(Filter::Greater, 2), "--o-o");
    EQ(out(Filter::Between, 3, 2), "-oo--");
    EQ(out(Filter::Outside, 2, 3), "o---o");
    EQ(out(Filter::Equal, 2 + 1e-12), "-o---");
    EQ(out(Filter::Empty, 0), "---o-");
    CHECK(w.hasFilter() && w.filteredRows() == 4 && std::isnan(w.columns[2].kept()[0]) && w.columns[2].data[0] == 2);
    out(Filter::GreaterEqual, 2);
    w.columns[0].convert(parseUnit("A").unit, parseUnit("mA").unit);
    w.columns[0].unit = "mA";
    w.recalc();
    CHECK(w.filteredRows() == 2 && w.columns[0].filter->a == 2000);
    EQ(filterText(w.columns[0]), "≥ 2000 mA");
    w.columns[0].filter.reset();
    w.columns[1].filter = Filter{Filter::Equal, 0, 0, {}, {"C2"}};
    w.recalc();
    CHECK(w.filteredRows() == 3 && !w.columns[0].isOut(1) && !w.columns[0].isOut(3));
    Worksheet visible;
    copyVisible(w, visible);
    CHECK(visible.rowCount() == 2 && visible.columns[0].data[0] == 2000 && visible.columns[1].text[1] == "C2" && visible.columns[2].formula.empty() &&
          visible.columns[2].data[0] == 4000 && !visible.hasFilter());
    w.columns[1].filter->op = Filter::NotContains;
    w.columns[1].filter->texts = {"vuo"};
    w.recalc();
    CHECK(w.filteredRows() == 2);
    w.columns[1].filter.reset();
    w.recalc();
    CHECK(w.filteredRows() == 0 && !w.columns[0].filtered);
    const auto d = distinctRows(w.columns[1], 5);
    CHECK(d.size() == 4 && w.columns[1].text[d.back()] == "Vuota" && w.columns[1].text[d[2]] == "C10");
    EQ(folded("ÈÀ Ωμ ΑΠ×C"), "èà ωμ απ×c");
    {   // a filter on potentials follows the electrode
        Worksheet e;
        put(e, "E", "V", {0, 0.1, 0.2});
        e.columns[0].chooseReference(electrodes()[0], 0, 298.15);
        e.columns[0].filter = Filter{Filter::Greater, 0.05, 0, {}, {}};
        for (const auto& x : electrodes()) {
            e.columns[0].changeReference(x, 7, 298.15);
            e.recalc();
            CHECK(e.filteredRows() == 1);
        }
    }

    // find and replace
    Column t;
    t.kind = ColumnKind::Text;
    t.text = {"Campione A", "campione b", "", "x"};
    Search s;
    s.what = "CAMPIONE";
    CHECK(matches(t, 0, s) && matches(t, 1, s) && !matches(t, 3, s) && replaceIn(t, 1, s, "C") && t.text[1] == "C b");
    s.matchCase = true;
    CHECK(!matches(t, 0, s));
    s = {"", false, true, '.'};
    CHECK(matches(t, 2, s) && !matches(t, 3, s) && replaceIn(t, 2, s, "vuota") && t.text[2] == "vuota");
    Column n;
    n.data = {1.5, 15, kNaN, 0.1 + 0.2, 1e-7};
    s = {"1,5", false, true, ','};
    CHECK(matches(n, 0, s) && !matches(n, 1, s) && replaceIn(n, 0, s, "2,5") && n.data[0] == 2.5);
    s.what = "0,3";
    CHECK(matches(n, 3, s));
    s = {"5", false, false, ','};
    CHECK(matches(n, 0, s) && replaceIn(n, 1, s, "0") && n.data[1] == 10);
    CHECK(!replaceIn(n, 0, s, "x") && n.data[0] == 2.5);
    s = {"", false, true, ','};
    CHECK(replaceIn(n, 2, s, "0") && n.data[2] == 0);
    n.formula = "1";
    CHECK(!replaceIn(n, 2, {"0", false, true, '.'}, "1"));

    // two sheets on a column, with other units
    Worksheet a, b;
    a.name = "Uno";
    b.name = "Due";
    put(a, "t", "s", {0, 60, 120, 60});
    put(a, "E", "V", {1, 2, 3, 4});
    put(b, "t", "min", {2, 1, 5, kNaN});
    put(b, "E", "V", {20, 10, 50, 99});
    words(b, "Nota", {"due", "uno", "cinque", "-"});
    auto joined = [&](Join::Keep keep, double tolerance = 0) {
        Worksheet r;
        join(a, 0, b, 0, {keep, tolerance, {0, 1}, {0, 1, 2}}, r);
        return r;
    };
    Worksheet r = joined(Join::Common);
    CHECK(r.rowCount() == 3 && r.columns.size() == 4 && r.columns[2].data == std::vector<double>({10, 20, 10}) && r.columns[3].text[1] == "due");
    EQ(r.columns[1].longName, "E (Uno)");
    EQ(r.columns[2].longName, "E (Due)");
    r = joined(Join::Left);
    CHECK(r.rowCount() == 4 && std::isnan(r.columns[2].data[0]) && r.columns[0].data[0] == 0);
    r = joined(Join::All);
    CHECK(r.rowCount() == 6 && r.columns[0].data[4] == 300 && r.columns[2].data[4] == 50 && std::isnan(r.columns[1].data[4]) && r.columns[2].data[5] == 99);
    a.columns[0].data[0] = 55;
    r = joined(Join::Common, 10);  // the nearest within ten seconds
    CHECK(r.rowCount() == 4 && r.columns[2].data[0] == 10 && r.columns[0].data[0] == 55);
    b.columns[1].filter = Filter{Filter::Greater, 15, 0, {}, {}};
    b.recalc();
    CHECK(joined(Join::Common).rowCount() == 1);
    b.columns[1].filter.reset();
    b.recalc();
    auto refused = [&](auto f) { try { f(); } catch (const std::invalid_argument&) { return true; } return false; };
    Worksheet none;
    CHECK(refused([&] { join(a, 0, b, 1, {}, none); }) && refused([&] { join(a, 0, b, 2, {}, none); }));
    b.columns[0].data = {100, 200};
    CHECK(refused([&] { joined(Join::Common); }));

    // pivot
    Worksheet p, q;
    words(p, "Materiale", {"NMC", "LFP", "NMC", "LFP", "NMC", "", "LFP"});
    put(p, "C-rate", "A", {1, 1, 2, 2, 1, 1, 1});
    put(p, "Q", "mAh", {10, 20, 30, 40, 14, 99, 22});
    CHECK(pivot(p, {{0}, 1, {2}, {Stat::Mean, Stat::Sd, Stat::Count}}, q) == 1);
    CHECK(q.columns.size() == 7 && q.columns[0].text == std::vector<std::string>({"LFP", "NMC"}));
    CHECK(q.columns[1].data == std::vector<double>({21, 12}) && std::fabs(q.columns[2].data[1] - std::sqrt(8.0)) < 1e-12 && q.columns[3].data == std::vector<double>({2, 2}) &&
          q.columns[4].data == std::vector<double>({40, 30}) && std::isnan(q.columns[5].data[0]));
    CHECK(q.columns[1].unit == "mAh" && q.columns[3].unit.empty() && q.columns[2].role == ColumnRole::YErr && q.columns[4].comment == "2 A");
    p.columns[2].masked.insert(0);
    Worksheet q2;
    pivot(p, {{1, 0}, -1, {2}, {Stat::Sum}}, q2);
    CHECK(q2.columns.size() == 3 && q2.columns[0].data == std::vector<double>({1, 1, 2, 2}) && q2.columns[2].data == std::vector<double>({42, 14, 40, 30}));
    Worksheet q3;
    pivot(p, {{0}, -1, {}, {Stat::Count}}, q3);
    CHECK(q3.columns[1].data == std::vector<double>({3, 3}));
    p.columns[2].unit = "°C";
    Worksheet q4;
    pivot(p, {{0}, -1, {2}, {Stat::Mean, Stat::Sem}}, q4);
    CHECK(q4.columns[1].unit == "°C" && q4.columns[2].unit == "K");
    CHECK(refused([&] { Worksheet x; pivot(p, {{0}, -1, {0}, {Stat::Mean}}, x); }) && refused([&] { Worksheet x; pivot(p, {{}, -1, {2}, {Stat::Mean}}, x); }));
}

static void testHertzFormula() {
    sing::Worksheet w;
    w.addColumn(sing::ColumnRole::X, "t", "s").data = {2, 4};
    w.addColumn(sing::ColumnRole::Y, "Q", "C").data = {1, 2};
    for (const char* f : {"1/A", "A^-1", "B/A^2", "A^(-1)*B"}) w.addColumn().formula = f;
    w.recalc();
    EQ(w.columns[2].unit, "Hz");
    EQ(w.columns[3].unit, "Hz");
    EQ(w.columns[4].unit, "C/s^2");
    EQ(w.columns[5].unit, "A");
    CHECK(w.columns[2].data[0] == 0.5 && w.columns[3].data[1] == 0.25 && w.columns[5].data[0] == 0.5);
}

static void testReference() {
    using namespace sing;
    auto near = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
    auto el = [](const char* id) { for (const auto& e : electrodes()) if (e.id == id) return e; return Electrode{}; };
    CHECK(std::fabs(nernstSlope(298.15) - 0.0591597) < 1e-6 && std::fabs(nernstSlope(353.15) - 0.070073) < 1e-6);
    Worksheet w;
    w.addColumn(ColumnRole::X, "E", "V");
    w.addColumn(ColumnRole::Y, "I", "mA");
    w.columns[0].data = {0.1, -0.25, kNaN, 1.0 / 3};
    w.columns[1].data = {1, 2, 3, 4};
    w.addColumn(ColumnRole::Y).formula = "A*2";
    const std::vector<double> was = w.columns[0].data;
    w.columns[1].chooseReference(el("SHE"), 0, 298.15);
    CHECK(!w.columns[1].reference && !w.columns[1].isPotential() && w.columns[0].isPotential());
    Column& c = w.columns[0];
    c.chooseReference(el("AgAgClSat"), 13, 298.15);
    w.recalc();
    CHECK(c.data[0] == 0.1 && c.data[3] == was[3] && c.axisLabel() == "E (V vs Ag/AgCl (sat. KCl))" && c.fileLabel() == "E vs Ag/AgCl (sat. KCl) (V)");
    c.changeReference(el("RHE"), 13, 298.15);
    w.recalc();
    const double up = 0.197 + 13 * nernstSlope(298.15);
    CHECK(near(c.data[0], 0.1 + up) && near(c.data[1], -0.25 + up) && isEmptyCell(c.data[2]) && near(w.columns[2].data[0], 2 * (0.1 + up)));
    // the temperature counts, the electrode of the measure too
    c.changeReference(el("DHE"), 13, 353.15);
    CHECK(near(c.data[0], 0.1 + 0.197 + 13 * nernstSlope(353.15)));
    c.changeReference(el("SCE"), 13, 353.15);
    CHECK(near(c.data[0], 0.1 + 0.197 - 0.241));
    // round and round: exactly the numbers of before
    for (int i = 0; i < 100; ++i)
        for (const Electrode& e : electrodes()) { c.changeReference(e, 7.3, 310); w.recalc(); }
    c.changeReference(el("AgAgClSat"), 7.3, 310);
    w.recalc();
    CHECK(c.data[0] == was[0] && c.data[1] == was[1] && c.data[3] == was[3]);
    // another unit, a cell written by hand, rows inserted and erased
    c.changeReference(el("SHE"), 0, 298.15);
    c.convert(parseUnit("V").unit, parseUnit("mV").unit);
    c.unit = "mV";
    c.setValue(1, 500);
    c.insertRow(0);
    c.setValue(0, 0);
    c.eraseRow(3);
    w.recalc();
    CHECK(c.data.size() == 4 && near(c.data[1], 297) && near(c.data[2], 500) && near(c.data[0], 0));
    c.changeReference(el("AgAgClSat"), 0, 298.15);
    CHECK(near(c.data[0], -197) && near(c.data[1], 100) && near(c.data[2], 303) && near(c.data[3], 1000.0 / 3));
    // chosen again: the original values, against another electrode
    c.changeReference(el("RHE"), 5, 298.15);
    c.chooseReference(el("SCE"), 5, 298.15);
    CHECK(near(c.data[1], 100) && c.reference->shown.id == "SCE" && c.reference->measured.id == "SCE");
    // fewer digits: nothing lost in the originals
    c.changeReference(el("SHE"), 0, 298.15);
    c.setFormat(NumberType::Integer, 32);
    w.recalc();
    CHECK(c.data[3] == 574);
    c.setFormat(NumberType::Float, 64);
    c.changeReference(el("SCE"), 0, 298.15);
    CHECK(near(c.data[3], 1000.0 / 3));
    // the unit corrected by hand, then no more a potential
    c.changeReference(el("SHE"), 0, 298.15);
    c.unit = "V";
    w.recalc();
    CHECK(near(c.data[1], 100.241));
    c.unit = "mA";
    w.recalc();
    CHECK(near(c.data[1], 100) && !c.reference);
    // a formula column
    Column& d = w.columns[2];
    d.formula = "B";
    d.unit = "V";
    d.unitAuto = false;
    w.columns[1].unit = "V";
    d.data.clear();
    w.recalc();
    d.chooseReference(el("SCE"), 0, 298.15);
    d.changeReference(el("SHE"), 0, 298.15);
    w.recalc();
    w.recalc();
    CHECK(near(d.data[0], 1.241));
    w.columns[1].setValue(0, 2);
    w.recalc();
    CHECK(near(d.data[0], 2.241));
}

void testExtrema() {
    std::printf("Massimi e minimi\n");
    using V = std::vector<size_t>;
    auto is = [](const sing::Extrema& e, V hi, V lo) { return e.maxima == hi && e.minima == lo; };
    CHECK(is(sing::findExtrema({0, 1, 5, 1, 0, 3, 0}), {2, 5}, {0, 4}));
    CHECK(is(sing::findExtrema({0, 1, 2, 3}), {3}, {0}));  // the ends of a slope
    CHECK(is(sing::findExtrema({3, 2, 1}), {0}, {2}));
    CHECK(is(sing::findExtrema({}), {}, {}));
    CHECK(is(sing::findExtrema({sing::kNaN, 2, sing::kNaN}), {1}, {1}));
    CHECK(is(sing::findExtrema({4, 4, 4}), {0}, {0}));
    CHECK(is(sing::findExtrema({0, 5, sing::kNaN, 1, 6, 0}), {1, 4}, {0, 3}) || is(sing::findExtrema({0, 5, sing::kNaN, 1, 6, 0}), {1, 4}, {0, 3, 5}));
    // two peaks with noise far below 3 %: still two
    std::vector<double> y;
    for (int k = 0; k <= 1000; ++k) {
        const double x = k / 100.0;
        y.push_back(std::exp(-std::pow(x - 3, 2)) + 0.5 * std::exp(-std::pow(x - 7, 2)) + 0.004 * std::sin(k * 2.7));
    }
    const sing::Extrema e = sing::findExtrema(y);
    CHECK(e.maxima.size() == 2 && std::abs(double(e.maxima[0]) - 300) < 12 && std::abs(double(e.maxima[1]) - 700) < 15);
}

void testRichText() {
    std::printf("Pedici e apici\n");
    auto shown = [](const std::string& t) {
        std::string o;
        for (const auto& r : sing::richText(t)) {
            const std::string kind = std::string(r.level < 0 ? "s" : r.level > 0 ? "u" : "") + (r.bold ? "b" : "") + (r.italic ? "i" : "");
            o += kind.empty() ? r.text : "<" + kind + ":" + r.text + ">";
        }
        return o;
    };
    const std::vector<std::pair<std::string, std::string>> cases{
        {"H/d2/dO", "H<s:2>O"}, {"cm/u-2/u", "cm<u:-2>"}, {"SO/d4/d/u2-/u", "SO<s:4><u:2->"}, {"/iE/i/dcorr/d", "<i:E><s:corr>"},
        {"/bA/ix/i/b", "<b:A><bi:x>"}, {"/ga/g e /gD/gE", "α e ΔE"}, {"50 mV/s", "50 mV/s"}, {"10 mV/s-20 mV/s", "10 mV/s-20 mV/s"},
        {"H/d2/d a 5 mAh/d", "H<s:2> a 5 mAh/d"}, {"5 mAh/d in H/d2/dO", "5 mAh/d in H<s:2>O"}, {"5 mAh/d, 6 mAh/d", "5 mAh/d, 6 mAh/d"}, {"V//dx//d", "V/dx/d"},
        {"100 mAh/g a 1 A/g", "100 mAh/g a 1 A/g"}, {"C/5", "C/5"}, {"/d/d", "/d/d"}, {"H/d2", "H/d2"}, {"", ""}, {"Capacità /uè/u", "Capacità <u:è>"}};
    for (const auto& [text, want] : cases) {
        CHECK(shown(text) == want);
        if (shown(text) != want) std::printf("  %s -> %s\n", text.c_str(), shown(text).c_str());
    }
}

void testElements() {
    std::printf("Elementi e masse molari\n");
    const auto& t = sing::elements();
    CHECK(t.size() == 118);
    for (const auto& [formula, name] : std::vector<std::pair<std::string, std::string>>{
             {"H2SO4", "MH2SO4"}, {"H₂SO₄", "MH2SO4"}, {"Ca(OH)2", "MCa_OH_2"}, {"CuSO4.5H2O", "MCuSO4_5H2O"}, {"CuSO₄·5H₂O", "MCuSO4_5H2O"}, {"SO4^2-", "MSO4"}, {"Fe2(SO4)3", "MFe2_SO4_3"}})
        CHECK(sing::molarMassName(formula) == name);
    std::set<std::string> symbols;
    std::set<std::pair<int, int>> places;
    int liquids = 0, gases = 0, fblock = 0;
    for (size_t k = 0; k < t.size(); ++k) {
        CHECK(t[k].z == int(k) + 1);
        symbols.insert(t[k].symbol);
        liquids += t[k].state == sing::ElementState::Liquid;
        gases += t[k].state == sing::ElementState::Gas;
        if (t[k].group()) places.insert({t[k].period(), t[k].group()});
        else ++fblock;
        if (k && !t[k].massNumber && !t[k - 1].massNumber) CHECK(t[k].mass > t[k - 1].mass * 0.97);  // few swaps: Ar-K, Co-Ni, Te-I
    }
    CHECK(symbols.size() == 118 && liquids == 2 && gases == 11 && fblock == 30 && places.size() == 88);
    auto at = [&](int z) { return std::pair<int, int>(t[size_t(z - 1)].period(), t[size_t(z - 1)].group()); };
    CHECK(at(1) == std::pair(1, 1) && at(2) == std::pair(1, 18) && at(5) == std::pair(2, 13) && at(12) == std::pair(3, 2));
    CHECK(at(21) == std::pair(4, 3) && at(26) == std::pair(4, 8) && at(56) == std::pair(6, 2) && at(72) == std::pair(6, 4) && at(80) == std::pair(6, 12) && at(118) == std::pair(7, 18));

    auto mass = [](const char* f, double want) {
        const sing::MolarMass m = sing::molarMass(f);
        if (!m.ok || std::fabs(m.mass - want) > 0.011) std::printf("  %s: %g, atteso %g %s\n", f, m.mass, want, m.error.c_str());
        return m.ok && std::fabs(m.mass - want) <= 0.011;
    };
    CHECK(mass("H2O", 18.015));
    CHECK(mass("H2SO4", 98.072));
    CHECK(mass("H₂SO₄", 98.072));
    CHECK(mass("Ca(OH)2", 74.092));
    CHECK(mass("CO", 28.010) && mass("Co", 58.933));
    CHECK(mass("CuSO4·5H2O", 249.677) && mass("CuSO4.5H2O", 249.677) && mass("CuSO4*5H2O", 249.677) && mass("CuSO4 · 5 H2O", 249.677));
    CHECK(mass("K4[Fe(CN)6]", 368.345) && mass("[Fe(CN)6]4-", 211.953) && mass("[Fe(CN)6]⁴⁻", 211.953));
    CHECK(mass("SO4^2-", 96.056) && mass("SO₄²⁻", 96.056) && mass("Na+", 22.990) && mass("NO3-", 62.004));
    CHECK(mass("Li0.5CoO2", 94.401) && mass("CH3(CH2)4COOH", 116.160) && mass("2H2O", 36.030));
    CHECK(sing::molarMass("CH3COOH").parts.size() == 3 && sing::molarMass("Tc2O7").uncertain && !sing::molarMass("H2O").uncertain);
    // the subscripts by themselves, while it is typed
    auto typed = [](const std::string& t) {
        std::string shown;
        for (char c : t) shown = sing::prettyFormula(shown + c);
        return shown;
    };
    for (const auto& [t, want] : std::vector<std::pair<std::string, std::string>>{{"H2SO4", "H₂SO₄"}, {"Ca(OH)2", "Ca(OH)₂"}, {"C12H22O11", "C₁₂H₂₂O₁₁"},
             {"CuSO4.5H2O", "CuSO₄·5H₂O"}, {"CuSO4*5H2O", "CuSO₄·5H₂O"}, {"Li0.5CoO2", "Li₀.₅CoO₂"}, {"SO4^2-", "SO₄²⁻"}, {"[Fe(CN)6]4-", "[Fe(CN)₆]⁴⁻"},
             {"Na+", "Na⁺"}, {"2H2O", "2H₂O"}, {"H3O^+", "H₃O⁺"}, {"X^10-", "X¹⁰⁻"}}) {
        if (typed(t) != want) std::printf("  %s -> %s, atteso %s\n", t.c_str(), typed(t).c_str(), want.c_str());
        CHECK(typed(t) == want && sing::prettyFormula(want) == want);
        CHECK(t[0] == 'X' || std::fabs(sing::molarMass(want).mass - sing::molarMass(t).mass) < 1e-9);
    }
    for (const char* bad : {"", "Xx2", "h2o", "Ca(OH", "CaOH)2", "H2O·", "(NH4]2", "5", "H-O"}) CHECK(!sing::molarMass(bad).ok && !sing::molarMass(bad).error.empty());
}

static void testBattery() {
    namespace b = sing::battery;
    // two cycles at 1 A: charge 100 s then 95 s of discharge, 90 and 81; rests between; 3.5 / 3.0 V
    std::vector<double> t, i, v, n;
    double now = 0;
    auto step = [&](double amps, double volts, double s, int cycle) {
        for (int k = 0; k <= 20; ++k) t.push_back(now + s * k / 20), i.push_back(amps), v.push_back(volts), n.push_back(cycle);
        now += s;
    };
    step(1, 3.5, 60, 1), step(0, 3.4, 30, 1), step(1, 3.5, 40, 1), step(0, 3.4, 10, 1), step(-1, 3, 95, 1), step(0, 3, 10, 1);
    step(1, 3.5, 90, 2), step(-1, 3, 81, 2);
    for (int cycles = 0; cycles < 2; ++cycles) {
        const auto r = b::analyse(t, i, v, cycles ? n : std::vector<double>(), {});
        CHECK(r.cycles.size() == 2 && r.halves.size() == 4);
        NEAR(r.cycles[0].qCharge, 100, 1e-12);
        NEAR(r.cycles[0].coulombic, 0.95, 1e-12);
        NEAR(r.cycles[1].coulombic, 0.9, 1e-12);
        NEAR(r.cycles[1].retention, 81.0 / 95, 1e-12);
        NEAR(r.cycles[0].eDischarge, 285, 1e-12);
        NEAR(r.cycles[0].vCharge, 3.5, 1e-12);
        NEAR(r.cycles[0].energetic, 285.0 / 350, 1e-12);
    }
    b::Options o;
    o.chargePositive = false;
    o.halfCell = true;
    auto r = b::analyse(t, i, {}, {}, o);
    NEAR(r.cycles[0].coulombic, 0.95, 1e-12);  // discharged first, 95 given back
    CHECK(std::isnan(r.cycles[0].eCharge));
    bool refused = false;
    std::vector<double> back = t;
    back[50] = 0;
    try { b::analyse(back, i, v, {}, {}); } catch (const std::invalid_argument&) { refused = true; }
    CHECK(refused);
    // a sloping curve with a plateau: the area is the capacity, the plateau a peak
    b::Half h;
    for (int k = 0; k <= 1000; ++k) h.q.push_back(k * 0.01), h.v.push_back(k < 400 ? 3 + k * 0.001 : k < 700 ? 3.4 : 3.4 + (k - 700) * 0.001);
    const auto d = b::differential(h, 0.01);
    double area = 0, top = 0, at = 0;
    for (size_t k = 0; k < d.v.size(); ++k) {
        area += d.dqdv[k] * 0.01;
        if (d.dqdv[k] > top) top = d.dqdv[k], at = d.v[k];
    }
    NEAR(area, 10, 1e-9);
    NEAR(at, 3.405, 0.004);
    NEAR(d.dqdv[10], 10, 1e-6);
}

static void testMethods() {
    namespace m = sing::echem;
    const double pi = 3.14159265358979323846, F = 96485.33212;
    // Koutecky-Levich: n = 3.7, jk = -50 A/m2 at 0.7 V
    const m::Electrolyte el;
    const double B = 0.62 * 3.7 * F * std::pow(el.D, 2.0 / 3) * std::pow(el.nu, -1.0 / 6) * el.C;
    std::vector<m::Curve> c;
    for (double rpm : {400.0, 900.0, 1600.0, 2500.0}) {
        m::Curve k;
        k.value = rpm;
        const double j = -1 / (1 / 50.0 + 1 / (B * std::sqrt(2 * pi * rpm / 60)));
        for (int s = 0; s <= 100; ++s) k.E.push_back(1 - s * 0.01), k.i.push_back(j * (s * 0.01 / 0.3));
        c.push_back(k);
    }
    const auto kl = m::koutecky(c, {0.7, 5.0}, el);
    CHECK(kl[0].ok && !kl[1].ok);
    NEAR(kl[0].n, 3.7, 1e-9);
    NEAR(kl[0].jk, -50, 1e-9);
    // Mott-Schottky: n and p type, 1e25 1/m3, eps 100, flat band 0.2 V
    const double slope = 2 / (100 * 8.8541878128e-12 * 1.602176634e-19 * 1e25), kT = 1.380649e-23 * 298.15 / 1.602176634e-19;
    for (int sign : {1, -1}) {
        std::vector<double> E, y;
        for (int k = 0; k < 20; ++k) E.push_back(0.2 + sign * (0.2 + k * 0.05)), y.push_back(slope * (sign * (E.back() - 0.2) - kT));
        const auto r = m::mottSchottky(E, y, 0, 0, 100, 298.15);
        CHECK(r.nType == (sign > 0));
        NEAR(r.carriers, 1e25, 1e-9);
        NEAR(r.flatBand, 0.2, 1e-9);
    }
    // double layer 1 mF with a faradaic slope that cancels out; peaks with D = 7e-10
    std::vector<m::Curve> cv, pk;
    std::vector<double> rate, height;
    const double k0 = 0.4463 * F * 1e-4 * 1.0 * std::sqrt(F / (8.314462618 * 298.15) * 7e-10);
    for (double r : {0.01, 0.02, 0.05, 0.1}) {
        m::Curve a, p;
        a.value = p.value = r;
        for (int s = 0; s <= 400; ++s) {
            const bool up = s <= 200;
            const double E = up ? s * 0.005 : (400 - s) * 0.005;
            a.E.push_back(E), a.i.push_back((up ? 1 : -1) * 1e-3 * r + 2e-6 * E);
            const double base = 1e-6 + 2e-6 * E, h = k0 * std::sqrt(r) * std::exp(-std::pow((E - (up ? 0.55 : 0.5)) / 0.05, 2));
            p.E.push_back(E), p.i.push_back(up ? base + h : -base - h);
        }
        cv.push_back(a), pk.push_back(p);
        const auto f = m::findPeak(p, true, {0.05, 0.3, 0, 0}), g = m::findPeak(p, false, {0.95, 0.75, 0, 0});
        CHECK(f.ok && g.ok);
        NEAR(f.E, 0.55, 1e-9);
        NEAR(g.height, -f.height, 1e-4);
        rate.push_back(r), height.push_back(f.height);
        CHECK(!m::findPeak(a, true, {}).ok);  // grows to the end
    }
    NEAR(m::doubleLayer(cv, 0.5).line.slope, 1e-3, 1e-9);
    const auto rs = m::randles(rate, height, 1, 1e-4, 1.0, 298.15);
    NEAR(rs.D, 7e-10, 1e-3);
    NEAR(rs.exponent, 0.5, 1e-3);
}

static void testModels() {
    namespace s = sing::stats;
    std::vector<double> x, y;
    unsigned seed = 7;
    auto noise = [&seed] { seed = seed * 1103515245u + 12345u; return ((seed >> 16) % 1000) / 1000.0 - 0.5; };
    for (int k = 0; k < 40; ++k) x.push_back(k * 0.25), y.push_back(3 + 2 * x.back() + 0.4 * noise());
    // the band of the same line, by three ways
    const auto l = s::linearRegression(x, y);
    const auto p = s::polynomialRegression(x, y, 1);
    const auto u = s::fitUserFunction("a+b*x", {"a", "b"}, {1, 1}, x, y);
    const std::vector<double> at{-1, 3, 12};
    const auto su = s::seMean("a+b*x", u, at);
    for (size_t k = 0; k < at.size(); ++k) {
        NEAR(p.seMean(at[k]), l.seMean(at[k]), 1e-9);
        NEAR(su[k], l.seMean(at[k]), 1e-4);
    }
    NEAR(l.seMean(0), l.seIntercept, 1e-12);
    // the line is enough: the parabola does not pay; on a parabola it does
    const auto q = s::polynomialRegression(x, y, 2);
    CHECK(s::criteria(l.rss, 40, 2).bic < s::criteria(q.rss, 40, 3).bic + 1);
    NEAR(s::fTestNested(l.rss, 2, q.rss, 3, 40), 2 * (1 - s::studentTCdf(std::fabs(q.coeffs[2] / q.se[2]), 37)), 1e-6);  // F = t²
    NEAR(s::criteria(10, 20, 2).aicc, 20 * std::log(0.5) + 6 + 24.0 / 16, 1e-12);
    // global: the same t for three curves, p a number of each
    std::vector<s::GlobalCurve> c;
    for (int k = 1; k <= 3; ++k) {
        s::GlobalCurve g;
        g.p = k;
        for (int j = 0; j < 30; ++j) g.x.push_back(j * 0.2), g.y.push_back(5 * k * std::exp(-g.x.back() / 1.7) + 0.3 * k * k);
        c.push_back(g);
    }
    const auto g = s::fitGlobal("A*exp(-x/t)+c*p^2", {"A", "t", "c"}, std::vector<std::vector<double>>(3, {1, 1, 0}), {false, true, true}, {false, false, false}, c);
    CHECK(g.freeCount == 5);
    NEAR(g.values[2][0], 15, 1e-5);
    NEAR(g.values[0][1], 1.7, 1e-5);
    NEAR(g.values[1][2], 0.3, 1e-5);
    NEAR(g.r2All, 1, 1e-9);
}

static void testSpace() {
    sing::Camera c;
    c.scale = 200, c.cx = 50, c.cy = 70;
    // there and back, and lengths seen from the front
    for (double az : {-35.0, 0.0, 90.0, 170.0})
        for (double el : {-90.0, 0.0, 28.0, 90.0}) {
            c.azimuth = az, c.elevation = el;
            const sing::P3 p = c.project({0.2, 0.9, 0.4}), q = c.unproject(p.x, p.y, p.z), mid = c.project({0.5, 0.5, 0.5});
            NEAR(q.x, 0.2, 1e-9);
            NEAR(q.y, 0.9, 1e-9);
            NEAR(q.z, 0.4, 1e-9);
            NEAR(mid.x, 50, 1e-9);
            NEAR(mid.y, 70, 1e-9);
            for (double x : {0.0, 1.0})
                for (double y : {0.0, 1.0})
                    for (double z : {0.0, 1.0}) {
                        const sing::P3 v = c.project({x, y, z});
                        CHECK(std::fabs(v.x - 50) <= c.halfWidth() * 200 + 1e-9 && std::fabs(v.y - 70) <= c.halfHeight() * 200 + 1e-9);
                    }
        }
    c.azimuth = c.elevation = 0;
    const sing::P3 a = c.project({0, 0, 0}), b = c.project({1, 0, 0}), up = c.project({0, 0, 1}), far1 = c.project({0, 1, 0});
    NEAR(b.x - a.x, 200, 1e-9);
    NEAR(a.y - up.y, 140, 1e-9);
    CHECK(far1.z < a.z);
    c.elevation = 90;
    CHECK(c.project({0, 1, 0}).y < c.project({0, 0, 0}).y && c.project({0, 0, 1}).z > c.project({0, 0, 0}).z);

    sing::P3 u{-1, 0.5, 0.5}, v{3, 0.5, 0.5};
    CHECK(sing::clipToBox(u, v));
    NEAR(u.x, 0, 1e-12);
    NEAR(v.x, 1, 1e-12);
    u = {-1, 2, 0.5}, v = {3, 2, 0.5};
    CHECK(!sing::clipToBox(u, v));

    // the nearer hides the farther, whatever comes first; outside the box nothing
    sing::DepthPicture d(0, 0, 20, 20, 2);
    CHECK(!d.drawn() && d.visible({5, 5, -100}, 0));
    auto at = [](double x, double y, double z, double ux) { sing::DepthPicture::Vertex w; w.at = {x, y, z}; w.unit = {ux, 0.5, 0.5}; return w; };
    d.triangle(at(0, 0, 5, 0), at(20, 0, 5, 1), at(0, 20, 5, 0), [](double, double) { return 0xff0000ffu; });
    d.triangle(at(0, 0, 1, 0), at(20, 0, 1, 1), at(0, 20, 1, 0), [](double, double) { return 0xffff0000u; });
    CHECK(d.drawn() && d.width() == 40 && d.colours()[4 * 40 + 4] == 0xff0000ffu && d.colours()[39 * 40 + 39] == 0);
    CHECK(!d.visible({3, 3, 4}, 0.5) && d.visible({3, 3, 4.8}, 0.5) && d.visible({3, 3, 6}, 0) && d.visible({19, 19, -9}, 0));
    double z = 0;
    CHECK(d.nearness(3, 3, z) && std::fabs(z - 5) < 1e-5 && !d.nearness(19, 19, z));
    sing::DepthPicture cut(0, 0, 20, 20, 2);
    cut.triangle(at(0, 0, 5, 0), at(20, 0, 5, 2), at(0, 20, 5, 0), [](double, double) { return 0xff0000ffu; });
    CHECK(cut.colours()[2 * 40 + 4] != 0 && cut.colours()[2 * 40 + 30] == 0);
}

static void testField() {
    // a grid with a missing point and one given twice
    std::vector<double> x, y, z;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 5; ++i)
            if (i != 2 || j != 1) x.push_back(i * 0.1), y.push_back(10.0 * j), z.push_back(i + 10 * j);
    x.push_back(0), y.push_back(0), z.push_back(2);
    sing::Field f = sing::makeField(x, y, z);
    CHECK(f.regular && f.x.size() == 5 && f.y.size() == 4);
    NEAR(f.cell(0, 0), 1, 1e-12);
    CHECK(std::isnan(f.cell(2, 1)));
    NEAR(f.at(0.35, 25), 28.5, 1e-9);
    CHECK(std::isnan(f.at(0.15, 5)) && std::isnan(f.at(-0.01, 5)));
    NEAR(f.at(0.1, 10), 11, 1e-12);  // on a point beside the missing one
    NEAR(f.nearest(0.44, 34), 34, 1e-12);
    CHECK(std::isnan(f.nearest(0.46, 0)));
    const auto e = sing::cellEdges(f.y);
    CHECK(e.size() == 5 && e[0] == -5 && e[4] == 35);

    // scattered points of a plane give the plane back, everywhere inside
    x.clear(), y.clear(), z.clear();
    unsigned seed = 7;
    auto rnd = [&seed] { seed = seed * 1103515245u + 12345u; return ((seed >> 16) & 0x7fff) / 32768.0; };
    for (double cx : {0.0, 1.0})
        for (double cy : {0.0, 1.0}) x.push_back(cx), y.push_back(cy);
    for (int k = 0; k < 3000; ++k) x.push_back(rnd()), y.push_back(rnd());
    for (size_t k = 0; k < x.size(); ++k) z.push_back(3 + 2 * x[k] - 5 * y[k]);
    f = sing::makeField(x, y, z);
    CHECK(!f.regular);
    int missing = 0;
    double worst = 0;
    for (size_t j = 0; j < f.y.size(); ++j)
        for (size_t i = 0; i < f.x.size(); ++i) {
            const double v = f.cell(i, j);
            if (!std::isfinite(v)) ++missing;
            else worst = std::max(worst, std::fabs(v - (3 + 2 * f.x[i] - 5 * f.y[j])));
        }
    CHECK(missing == 0);
    CHECK(worst < 1e-6);
    double area = 0;  // the triangles cover the square once
    const auto t = sing::triangulate(x, y);
    for (const auto& k : t) {
        const size_t a = static_cast<size_t>(k[0]), b = static_cast<size_t>(k[1]), c = static_cast<size_t>(k[2]);
        area += std::fabs((x[b] - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (y[b] - y[a])) / 2;
    }
    NEAR(area, 1, 1e-6);

    // contour of a cone: a circle
    x.clear(), y.clear(), z.clear();
    for (int j = 0; j <= 80; ++j)
        for (int i = 0; i <= 80; ++i) x.push_back(i / 40.0 - 1), y.push_back(j / 40.0 - 1), z.push_back(std::hypot(x.back(), y.back()));
    f = sing::makeField(x, y, z);
    double length = 0;
    worst = 0;
    for (const auto& s : sing::contour(f, 0.5)) {
        length += std::hypot(s.x1 - s.x0, s.y1 - s.y0);
        worst = std::max(worst, std::fabs(std::hypot(s.x0, s.y0) - 0.5));
    }
    NEAR(length, 3.14159265, 1e-3);
    CHECK(worst < 1e-3);
    CHECK((sing::roundLevels(0, 10, 4) == std::vector<double>{2, 4, 6, 8}));
    CHECK(sing::makeField({1, 1}, {1, 2}, {1, 2}).empty());
}

// ---------------------------------------------------------------- peaks

static void testPeaks() {
    std::printf("Picchi\n");
    namespace pk = sing::peaks;
    std::mt19937 random(11);
    std::normal_distribution<double> gauss(0, 1);
    struct P {
        double x, h, w, eta;
    };
    auto curve = [&](double lo, double hi, int n, const std::vector<P>& ps, const std::function<double(double)>& base, double sd) {
        pk::Curve c;
        for (int i = 0; i < n; ++i) {
            const double x = lo + (hi - lo) * i / (n - 1);
            double y = base(x) + sd * gauss(random);
            for (const P& p : ps) y += p.h * pk::shape(x - p.x, p.w, p.eta);
            c.x.push_back(x);
            c.y.push_back(y);
        }
        return c;
    };
    const double pi = 3.14159265358979;
    NEAR(pk::shape(0.5, 1, 0.3), 0.5, 1e-12);
    NEAR(pk::shapeArea(2, 1), pi, 1e-12);
    NEAR(pk::shapeArea(1, 0), 1.0644670194312, 1e-12);

    // three overlapped Gaussians with no noise: exactly theirs
    auto none = [](double) { return 0.0; };
    auto c = curve(0, 100, 1001, {{40, 10, 6, 0}, {47, 5, 8, 0}, {70, 2, 5, 0}}, none, 0);
    pk::Options o;
    o.baseline = pk::Baseline::None;
    o.shape = pk::Shape::Gaussian;
    auto f = pk::fit(c, {39, 48, 71}, o);
    CHECK(f.peaks.size() == 3);
    NEAR(f.peaks[0].x, 40, 1e-6);
    NEAR(f.peaks[0].height, 10, 1e-6);
    NEAR(f.peaks[1].fwhm, 8, 1e-5);
    NEAR(f.peaks[1].area, 5 * 8 * 1.0644670194312, 1e-5);
    CHECK(f.r2 > 0.999999);
    // they point down
    auto d = c;
    for (double& y : d.y) y = 100 - y;
    o.down = true;
    o.baseline = pk::Baseline::Line;
    f = pk::fit(d, {39, 48, 71}, o);
    NEAR(f.peaks[1].height, -5, 1e-4);
    NEAR(f.peaks[2].area, -10 * 1.0644670194312, 1e-4);
    NEAR(f.base[500], 100, 1e-4);
    // the same width for all, wrong here: one number
    o.down = false;
    o.baseline = pk::Baseline::None;
    o.sharedWidth = true;
    f = pk::fit(c, {39, 48, 71}, o);
    CHECK(f.peaks[0].fwhm == f.peaks[1].fwhm && f.peaks[1].fwhm == f.peaks[2].fwhm);

    // Raman of a carbon: D and G on a fluorescence that bends, with noise
    auto glow = [](double x) { return 800 + 600 * std::exp(-x / 900) + 1e-4 * (x - 1500) * (x - 1500); };
    c = curve(800, 2000, 1200, {{1345, 900, 120, 0.8}, {1590, 1000, 70, 0.7}}, glow, 12);
    o = {};
    o.stiffness = 0.5;
    auto found = pk::find(c, o);
    CHECK(found.size() == 2);
    if (found.size() == 2) {
        NEAR(found[0], 1345, 0.01);
        NEAR(found[1], 1590, 0.01);
        o.baseline = pk::Baseline::Auto;
        f = pk::fit(c, found, o);
        std::printf("  Raman: D %.1f h %.0f w %.0f, G %.1f h %.0f w %.0f, sd %.1f\n", f.peaks[0].x, f.peaks[0].height, f.peaks[0].fwhm, f.peaks[1].x, f.peaks[1].height, f.peaks[1].fwhm, f.sd);
        NEAR(f.peaks[0].x, 1345, 0.002);
        NEAR(f.peaks[1].x, 1590, 0.002);
        NEAR(f.peaks[0].height / f.peaks[1].height, 0.9, 0.05);
        CHECK(f.sd < 16);
    }
    // only noise: no peaks
    CHECK(pk::find(curve(0, 100, 2000, {}, [](double x) { return 5 + x / 50; }, 1), o).empty());

    // the errors declared are those that the noise makes
    o = {};
    o.baseline = pk::Baseline::Line;
    o.shape = pk::Shape::PseudoVoigt;
    double sx = 0, sa = 0, ex = 0, ea = 0;
    const double area = 100 * pk::shapeArea(4, 0.4);
    for (int k = 0; k < 60; ++k) {
        f = pk::fit(curve(0, 60, 600, {{30, 100, 4, 0.4}}, [](double x) { return 20 + x / 10; }, 3), {29}, o);
        sx += std::pow(f.peaks[0].x - 30, 2), sa += std::pow(f.peaks[0].area - area, 2);
        ex += std::pow(f.peaks[0].seX, 2), ea += std::pow(f.peaks[0].seArea, 2);
    }
    std::printf("  errori: posizione %.2f, area %.2f volte quelli dichiarati\n", std::sqrt(sx / ex), std::sqrt(sa / ea));
    NEAR(std::sqrt(sx / ex), 1, 0.3);
    NEAR(std::sqrt(sa / ea), 1, 0.3);

    // silicon with a copper tube: a = 5.4310 angstrom, both lines, crystallites of 40 nm
    const pk::Radiation& cu = pk::radiations()[0];
    pk::Doublet two{cu.a2 / cu.a1, pi / 180, 0.5};
    std::vector<P> lines;
    std::vector<double> ds;
    for (auto [n, h] : std::vector<std::pair<double, double>>{{3, 1000}, {8, 550}, {11, 300}, {16, 60}, {19, 110}, {24, 120}}) {
        ds.push_back(5.4310 / std::sqrt(n));
        const double t = 2 * std::asin(cu.a1 / 2 / ds.back()), w = 0.9 * cu.a1 / (400 * std::cos(t / 2)) * 180 / pi;
        lines.push_back({t * 180 / pi, h, w, 1});
        lines.push_back({two.second(t * 180 / pi), h / 2, w, 1});
    }
    c = curve(20, 95, 3751, lines, [](double x) { return 60 + 200 * std::exp(-x / 15); }, 2);
    o = {};
    o.doublet = two;
    o.baseline = pk::Baseline::Auto;
    o.shape = pk::Shape::Lorentzian;
    const auto begin = std::chrono::steady_clock::now();
    found = pk::find(c, o);
    CHECK(found.size() == 6);
    if (found.size() == 6) {
        f = pk::fit(c, found, o);
        std::printf("  XRD: %zu picchi in %.2f s\n", found.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
        for (size_t k = 0; k < 6; ++k) {
            const auto s = pk::spacing(f.peaks[k].x * pi / 180, f.peaks[k].seX * pi / 180, cu.a1);
            const auto size = pk::scherrer(f.peaks[k].x * pi / 180, f.peaks[k].fwhm * pi / 180, f.peaks[k].seFwhm * pi / 180, 1, cu.a1, 0.9, 0);
            NEAR(s.v, ds[k], 2e-4);
            NEAR(size.v, 400, 0.12);
        }
    }
    // Scherrer by hand, and the width of the instrument
    NEAR(pk::spacing(28.442 * pi / 180, 0, 1.540593).v, 3.1356, 1e-4);
    NEAR(pk::scherrer(0.5, 0.005, 0, 0, 1.54, 0.9, 0.003).v, 0.9 * 1.54 / (0.004 * std::cos(0.25)), 1e-9);
    NEAR(pk::scherrer(0.5, 0.005, 0, 1, 1.54, 0.9, 0.003).v, 0.9 * 1.54 / (0.002 * std::cos(0.25)), 1e-9);
    CHECK(std::isnan(pk::scherrer(0.5, 0.003, 0, 0, 1.54, 0.9, 0.003).v));

    // the baseline through points, and what cannot be done
    c = curve(0, 100, 501, {{50, 10, 6, 0}}, [](double x) { return 2 + 0.03 * x; }, 0);
    o = {};
    o.baseline = pk::Baseline::Points;
    o.points = {5, 95};
    o.shape = pk::Shape::Gaussian;
    f = pk::fit(c, {50}, o);
    NEAR(f.base[250], 3.5, 1e-6);
    NEAR(f.peaks[0].height, 10, 1e-5);
    std::reverse(c.x.begin(), c.x.end());
    std::reverse(c.y.begin(), c.y.end());
    o.lo = 30;
    o.hi = 70;
    const auto part = pk::prepare(c.x, c.y, o);
    CHECK(part.x.front() == 30 && part.x.back() == 70 && part.x.size() == 201);
    auto refused = [&](const std::function<void()>& g) {
        try {
            g();
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    CHECK(refused([&] { pk::fit(part, {}, o); }));
    CHECK(refused([&] { pk::fit(part, {90}, o); }));
    o.points = {40};
    CHECK(refused([&] { pk::fit(part, {50}, o); }));
}

int main() {
    testPeaks();
    testBattery();
    testMethods();
    testModels();
    testField();
    testSpace();
    std::printf("Unità\n");
    testUnits();
    std::printf("Formule\n");
    testExpressions();
    std::printf("Foglio\n");
    testWorksheet();
    std::printf("Importazione\n");
    testImport();
    testZip();
    testCellTable();
    std::printf("Spline\n");
    testSpline();
    std::printf("EIS\n");
    testEis();
    std::printf("Voltammetria\n");
    testVolt();
    std::printf("Statistica\n");
    testStats();
    testMoreTests();
    std::printf("Segnali\n");
    testSignals();
    std::printf("Funzioni standard nelle formule\n");
    testMoreFunctions();
    testCells();
    testConstants();
    testConstantFormulas();
    testFormats();
    testNotNumbers();
    testRenames();
    testRows();
    testBareConstants();
    testChromatography();
    testReference();
    testHertzFormula();
    testTables();
    testExtrema();
    testRichText();
    testElements();
    std::printf("Cinetica (Tafel, Butler-Volmer)\n");
    testKinetics();
    std::printf("Localizzazione di sistema\n");
    testLocale();
    std::printf("\n%d controlli superati, %d falliti\n", gPass, gFail);
    return gFail ? 1 : 0;
}
