/* diag-vxx-flags: -std=c++20 -fsema2 */
// sema2 refuses what it has no rule for yet, naming the subclause; each
// declaration is analysed, so each refusal is reported.
int add() { return 1 + 2; }
int parameter(int c) { return parameter(c); }
static int storage_class() { return 0; }
int braced() { return {}; }
int long_literal() { return 0L; }
long fundamental() { return 0; }
int declaration() { struct L {}; return 0; }
namespace {}
