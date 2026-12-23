// General analysis and statistics: descriptive statistics, histograms,
// regressions, nonlinear fit of user formulas, smoothing, hypothesis tests.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/linalg.h"

namespace sing::stats {

// ---------------------------------------------------------- distributions
double normalCdf(double z);
double studentTCdf(double t, double dof);
double studentTTwoSidedP(double t, double dof);
double studentTQuantile(double p, double dof);  // inverse CDF
double fSurvival(double F, double d1, double d2);  // P(F' > F)
double chi2Survival(double x, double dof);
double incompleteBeta(double a, double b, double x);
double incompleteGammaP(double a, double x);

// ------------------------------------------------------------ descriptive
struct Descriptive {
    int n = 0, missing = 0;
    double mean = 0, sd = 0, sem = 0, variance = 0;
    double min = 0, q1 = 0, median = 0, q3 = 0, max = 0, range = 0, iqr = 0;
    double sum = 0, skewness = 0, kurtosis = 0, cv = 0;  // kurtosis = excess
};
Descriptive describe(const std::vector<double>& v);

struct Histogram {
    std::vector<double> edges;    // bins + 1
    std::vector<double> centers;
    std::vector<double> counts;
    double binWidth = 0;
};
// bins <= 0: Freedman–Diaconis (Sturges when the IQR is zero)
Histogram histogram(const std::vector<double>& v, int bins = 0);

// ------------------------------------------------------------ regressions
struct LinearFit {
    double slope = 0, intercept = 0, seSlope = 0, seIntercept = 0;
    double r = 0, r2 = 0, adjR2 = 0, rss = 0, sigma = 0, pSlope = 0;
    int n = 0, dof = 0;
    bool throughOrigin = false;
    double xMean = 0, sxx = 0, sw = 0;  // for the band
    double seMean(double x) const;      // standard error of the line at x
};
// weights w_i (e.g. 1/sigma_i^2) optional; NaN pairs skipped
LinearFit linearRegression(const std::vector<double>& x, const std::vector<double>& y,
                           const std::vector<double>* w = nullptr, bool throughOrigin = false);

struct PolyFit {
    std::vector<double> coeffs, se;  // c0 + c1 x + c2 x^2 ...
    double r2 = 0, adjR2 = 0, rss = 0;
    int n = 0, dof = 0;
    double eval(double x) const;
    double seMean(double x) const;
    double centre = 0, scale = 1;  // cov is of the powers of (x - centre)/scale
    Mat cov;
};
PolyFit polynomialRegression(const std::vector<double>& x, const std::vector<double>& y, int order,
                             const std::vector<double>* w = nullptr);

// ------------------------------------------------------ nonlinear user fit
struct UserFitResult {
    std::vector<std::string> names;
    std::vector<double> values, stderr_;
    double chi2 = 0, chi2Reduced = 0, r2 = 0;
    int n = 0, dof = 0;
    bool success = false;
    std::string message;
    std::vector<std::string> warnings;
    Mat cov;  // of the parameters, chi2Reduced included; zero where fixed
};
// Standard error of the curve of a fit at each x.
std::vector<double> seMean(const std::string& formula, const UserFitResult& r, const std::vector<double>& x);

// ------------------------------------------------------------- comparison
// Of models fitted to the same n points by least squares, k parameters each.
struct Criteria {
    double aic = 0, aicc = 0, bic = 0;
};
Criteria criteria(double rss, int n, int k);
// F test of a model against a simpler one that it contains: the probability
// that the improvement comes by chance.
double fTestNested(double rssSimple, int kSimple, double rssFull, int kFull, int n, double* F = nullptr);

// ------------------------------------------------------------- global fit
// One formula on many curves: some parameters are the same for all of them.
struct GlobalCurve {
    std::vector<double> x, y;
    double p = 0;  // a number of the curve, "p" in the formula
};
struct GlobalFit {
    std::vector<std::string> names;
    std::vector<std::vector<double>> values, stderr_;  // by curve, then by parameter; NaN error: fixed
    std::vector<double> r2;                            // by curve
    double chi2 = 0, chi2Reduced = 0, r2All = 0;
    int n = 0, dof = 0, freeCount = 0;
    bool success = false;
    std::string message;
};
// init: by curve, then by parameter. evenly: each curve weighs by its own range.
GlobalFit fitGlobal(const std::string& formula, const std::vector<std::string>& names, const std::vector<std::vector<double>>& init,
                    const std::vector<bool>& shared, const std::vector<bool>& fixed, const std::vector<GlobalCurve>& curves, bool evenly = false);

// Parameters of a formula in x: every free name except x and the constants.
std::vector<std::string> formulaParameters(const std::string& formula, std::string* err = nullptr);

// Evaluates y = f(x; params). Throws std::invalid_argument on errors.
std::vector<double> evalUserFunction(const std::string& formula, const std::vector<std::string>& names,
                                     const std::vector<double>& values, const std::vector<double>& x);

// Throws std::invalid_argument with an Italian message.
UserFitResult fitUserFunction(const std::string& formula, const std::vector<std::string>& names,
                              const std::vector<double>& init, const std::vector<double>& x,
                              const std::vector<double>& y, const std::vector<double>* w = nullptr,
                              const std::vector<bool>* fixed = nullptr);

struct FitPreset {
    const char* name;
    const char* formula;
    const char* description;
    // initial values from the data, in the order of formulaParameters(formula)
    std::function<std::vector<double>(const std::vector<double>&, const std::vector<double>&)> guess;
};
const std::vector<FitPreset>& fitPresets();

// --------------------------------------------------------------- smoothing
std::vector<double> movingAverage(const std::vector<double>& y, int window);
std::vector<double> savitzkyGolay(const std::vector<double>& y, int window, int order, int deriv = 0);

// ------------------------------------------------------------------ tests
struct TTest {
    std::string kind;
    double t = 0, dof = 0, p = 0;
    double mean1 = 0, mean2 = 0, diff = 0, ciLow = 0, ciHigh = 0;  // 95 % CI of the difference
    int n1 = 0, n2 = 0;
};
TTest tTestOneSample(const std::vector<double>& x, double mu0);
TTest tTestTwoSample(const std::vector<double>& x, const std::vector<double>& y, bool equalVariance);
TTest tTestPaired(const std::vector<double>& x, const std::vector<double>& y);

struct Anova {
    double ssBetween = 0, ssWithin = 0, msBetween = 0, msWithin = 0, F = 0, p = 0;
    int dfBetween = 0, dfWithin = 0;
    std::vector<double> means;
    std::vector<int> counts;
};
Anova anovaOneWay(const std::vector<std::vector<double>>& groups);

struct Correlation {
    double r = 0, p = 0;
    int n = 0;
};
Correlation pearson(const std::vector<double>& x, const std::vector<double>& y);
Correlation spearman(const std::vector<double>& x, const std::vector<double>& y);

}  // namespace sing::stats
