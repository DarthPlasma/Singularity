// Tests beyond the t test: groups compared two by two, two factors, ranks,
// normality; and principal components.
#pragma once

#include <string>
#include <vector>

#include "stats/stats.h"

namespace sing::stats {

using Groups = std::vector<std::vector<double>>;  // NaN are skipped; each function throws std::invalid_argument when there are too few

double normalQuantile(double p);
// Of the range of k means over their standard error (Tukey).
double studentizedRangeSurvival(double q, int k, double dof);
double studentizedRangeQuantile(double p, int k, double dof);  // P(Q < q) = p

struct Test {
    double statistic = 0, df1 = 0, df2 = 0, p = 1;
};
Test levene(const Groups& g);  // Brown-Forsythe: from the medians
Test welchAnova(const Groups& g);
Test kruskalWallis(const Groups& g);
Test friedman(const Groups& g);  // columns of the same rows; rows with a gap are left out

// Two groups by their ranks. Exact below 50 values each if none are equal.
struct RankTest {
    double statistic = 0, z = 0, p = 1;
    double shift = 0;  // Hodges-Lehmann: how much the first is above the second
    int n1 = 0, n2 = 0;
    bool exact = false;
};
RankTest mannWhitney(const std::vector<double>& x, const std::vector<double>& y);
RankTest wilcoxonPaired(const std::vector<double>& x, const std::vector<double>& y);  // statistic: the smaller sum of ranks

// ----------------------------------------------------------- two by two
enum class PostHoc { Tukey, Bonferroni, Holm, GamesHowell, Dunn };
struct Pair {
    int a = 0, b = 0;
    double diff = 0;             // of the means, a - b; of the mean ranks for Dunn
    double low = 0, high = 0;    // simultaneous interval; NaN for Holm and Dunn
    double p = 1;                // corrected for the number of comparisons
};
std::vector<Pair> compareAll(const Groups& g, PostHoc how, double alpha = 0.05);
// Groups with a letter in common do not differ: "a", "ab", "b"; the first
// letter is of the highest group.
std::vector<std::string> letters(const std::vector<double>& centre, const std::vector<Pair>& pairs, double alpha = 0.05);

// ---------------------------------------------------------- two factors
struct Effect {
    double ss = 0, ms = 0, F = 0, p = 1, eta2 = 0;  // eta2: partial
    int df = 0;
};
struct TwoWay {
    Effect a, b, ab, error;
    double ssTotal = 0;
    int n = 0;
    bool interaction = false, balanced = false;
    // by level of a, then of b
    std::vector<std::vector<double>> mean, sd;
    std::vector<std::vector<int>> count;
};
// a, b: levels from 0. Sums of squares of type III: each effect with all the
// others in the model, so that groups may be of different sizes.
TwoWay anovaTwoWay(const std::vector<double>& y, const std::vector<int>& a, const std::vector<int>& b, bool interaction);

// ------------------------------------------------------------ normality
Test shapiroWilk(const std::vector<double>& x);      // 3 to 5000 values
Test andersonDarling(const std::vector<double>& x);  // mean and deviation from the data
struct QQ {
    std::vector<double> expected, value;
    double mean = 0, sd = 0;
};
QQ qqNormal(const std::vector<double>& x);

// ------------------------------------------------- principal components
struct Pca {
    std::vector<double> eigenvalue, share;  // of all of them; share: 0..1
    Mat scores;                             // rows x components
    Mat loadings;                           // variables x components: the directions, of length 1
    std::vector<double> mean, scale;
};
// data: rows are samples, columns are variables, no NaN. standard: each
// variable over its deviation. components: how many in scores and loadings, 0
// all, -1 those that explain 95 % (at least two). The largest loading of each
// component is positive.
Pca pca(const Mat& data, bool standard, int components = 0);

}  // namespace sing::stats
