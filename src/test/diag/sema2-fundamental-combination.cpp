/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.type]/2: type-specifiers Table 14 does not combine, refused by the
   parser before analysis */
int long long long a;
signed unsigned b;
short long c;
bool int e;
