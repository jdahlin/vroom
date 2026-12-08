/* Scalar arguments past the argument registers, built by the direct VIR
   builder (doc/PLAN-cxx-vir.md): each takes the stack slot of its size and
   alignment (x86-64: eight bytes each; Apple's arm64 packs them). */
#ifndef SHARED_H
#define SHARED_H

long longs(long a, long b, long c, long d, long e, long f, long g, long h,
           long i, long j, long k);
double doubles(double a, double b, double c, double d, double e, double f,
               double g, double h, double i, double j);
long narrow(int a, int b, int c, int d, int e, int f, int g, int h, char i,
            bool j, short k, int l, unsigned char m);
double mixed(long a, double b, long c, double d, long e, double f, long g,
             double h, long i, double j, long k, double l, long m, double n,
             long o, double p, float q, long r, float s, double t);

#endif
