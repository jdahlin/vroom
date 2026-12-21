/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.viable]/3: no viable function, and clang's note for each
   candidate (its argument count, its object, its conversions) */
struct U { int g(); int g(int); };
int u6(const U &c){ return c.g(); }
int f4(int*, int);
int f4(double*, int);
int w6(){ return f4(0.0, 1); }
int k4(int, int*);
int k4(int, double*);
int v6(float *p){ return k4(1, p); }
