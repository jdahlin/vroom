typedef __int128 w2 __attribute__((vector_size(32)));
typedef long double l2 __attribute__((vector_size(32)));

w2 add(w2 a, w2 b);
l2 scale(l2 v, int n);
long mixed(long a, w2 v, long b, l2 l);
