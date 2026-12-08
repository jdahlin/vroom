typedef __builtin_va_list va_list;

struct Pair { long a, b; };
struct Floats { float x, y, z; };
struct Doubles { double v[4]; };
struct Mixed { double d; int i; };
struct Big { long v[5]; };
struct Empty {};

/* n rounds of: Pair, Floats, Doubles, Mixed, Empty, Big, __int128,
   long double, int, double */
void take(int n, ...);
void take_list(int n, va_list ap);
void run();
