/* diag-vxx-flags: -Wold-style-cast */
/* [impl.clang] -Wold-style-cast: a C-style cast to a type but cv void; not a
   functional or named cast, not in a #pragma GCC diagnostic ignored region
   (also in a function body, analysed after the pragma that ends the region
   was read) */
double a = 1.0;
int f(double d) { (void)d; return (int)d; }
int g(double d) { return int(d) + static_cast<int>(d); }
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
int h() { return (int)a; }
int i = (int)a;
#pragma GCC diagnostic pop
int j() { return (int)a; }
