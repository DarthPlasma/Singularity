// Menu Statistica, beyond the t test: groups compared, two factors, ranks,
// normality and principal components. Each makes sheets, a graph and a record.
#pragma once

#include <QList>

#include "app/Results.h"
#include "stats/tests.h"

namespace analysis {

// The groups: a column for each, or one of values and one that says the group.
struct GroupsOf {
    quint64 sheet = 0;
    QList<int> columns;
    int value = -1, factor = -1;  // instead of columns
};
struct NamedGroups {
    QStringList names;
    sing::stats::Groups values;  // in the unit of the first one
    QString unit, quantity;
};
NamedGroups groupsOf(const Project& p, const GroupsOf& g);  // throws

struct CompareGroups {
    enum Test { Anova, Welch, Kruskal } test = Anova;
    // Two by two: for Welch it is Games-Howell and for Kruskal Dunn, if not None.
    enum Pairs { None, Tukey, Bonferroni, Holm } pairs = Tukey;
    double alpha = 0.05;
};
Done compareGroups(MainWindow& mw, const GroupsOf& g, const CompareGroups& c);
void compareGroupsAsking(MainWindow& mw);

struct TwoFactors {
    quint64 sheet = 0;
    int value = -1, a = -1, b = -1;
    bool interaction = true;
    double alpha = 0.05;
};
Done twoFactors(MainWindow& mw, const TwoFactors& c);
void twoFactorsAsking(MainWindow& mw);

enum class RankKind { MannWhitney, Wilcoxon, Friedman };
Done rankTest(MainWindow& mw, quint64 sheet, const QList<int>& columns, RankKind kind, double alpha = 0.05);
void rankTestAsking(MainWindow& mw);

Done normality(MainWindow& mw, quint64 sheet, const QList<int>& columns, double alpha = 0.05);
void normalityAsking(MainWindow& mw);

struct Components {
    quint64 sheet = 0;
    QList<int> columns;
    int label = -1;       // names of the rows, or their group
    bool standard = true;
    int keep = 0;         // 0: those that explain 95 %, at least two
};
Done components(MainWindow& mw, const Components& c);
void componentsAsking(MainWindow& mw);

}  // namespace analysis
