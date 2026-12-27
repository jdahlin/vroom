/* [basic.def.odr]/7: a function or variable that a discarded-value expression names is odr-used, and defined; an unused internal variable whose initialization has no effect but its value is not */
template <int> void in_cast() {}
template <int> void alone() {}
template <class T> void of_conditional() {}
template <class T> struct S { static void f() {} void g() {} };
inline void inline_one() {}
static void static_one() {}
struct Empty {};
static Empty to, from;
int outside = 1;
volatile int device = 2;
static int copied = outside;
static int self = self;
static int effect = outside++;
static int device_read = device;
static int kept = outside;
int main()
{
    (void)in_cast<0>;
    (void)&in_cast<1>;
    (void)S<int>::f;
    (void)&S<int>::g;
    (void)inline_one;
    (void)static_one;
    alone<0>;
    outside ? of_conditional<int> : of_conditional<char>;
    to = from;
    return kept - 2;
}
