// Core checks. Reference numbers come from the Python tools (IMPeDANCE,
// voltammetria_integrazione.py, scipy) on the same data.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/expr.h"
#include "core/spline.h"
#include "core/textio.h"
#include "core/units.h"
#include "core/worksheet.h"
#include "eis/eisfit.h"
#include "stats/stats.h"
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


#include "electro/kinetics.h"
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
static void testLocale() {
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

int main() {
    std::printf("Unità\n");
    testUnits();
    std::printf("Formule\n");
    testExpressions();
    std::printf("Foglio\n");
    testWorksheet();
    std::printf("Importazione\n");
    testImport();
    std::printf("Spline\n");
    testSpline();
    std::printf("EIS\n");
    testEis();
    std::printf("Voltammetria\n");
    testVolt();
    std::printf("Statistica\n");
    testStats();
    std::printf("Funzioni standard nelle formule\n");
    testMoreFunctions();
    std::printf("Cinetica (Tafel, Butler-Volmer)\n");
    testKinetics();
    std::printf("Localizzazione di sistema\n");
    testLocale();
    std::printf("\n%d controlli superati, %d falliti\n", gPass, gFail);
    return gFail ? 1 : 0;
}
