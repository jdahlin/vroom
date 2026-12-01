/* diag-vpp-flags: --target=x86_64-linux-gnu */
#define P __attribute__((preserve_most))
P long g(long a, long b);
long plain(long a, long b);
P long changed(long a, long b) { __attribute__((musttail)) return g(b, a); }
