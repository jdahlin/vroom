/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording and [expr.type.conv] */
typedef int &IR;
int n = IR();
