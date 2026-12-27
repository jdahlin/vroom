//% flags -fexceptions
// [except.handle]: handlers whose type depends on a template parameter.
extern "C" int putchar(int);
static void number(int n)
{
    if (n < 0) {
        putchar('-');
        n = -n;
    }
    if (n > 9)
        number(n / 10);
    putchar('0' + n % 10);
}
static void P(const char *name, int a = 0, int b = 0)
{
    for (; *name; name++)
        putchar(*name);
    putchar(' ');
    number(a);
    putchar(' ');
    number(b);
    putchar('\n');
}
struct E { int v; E(int v) : v(v) {} E(const E &o) : v(o.v + 1) { P("copy", v); } ~E() { P("~", v); } };
struct F : E { F(int v) : E(v) {} F(const F &o) : E(o) {} };
template <class T> int by_ref(int k) { try { T t(k); if (k) throw t; return 0; } catch (const T &t) { return t.v; } }
template <class T> int by_value(int k) { try { T t(k); throw t; } catch (T t) { t.v += 5; return t.v; } catch (T *p) { return -1; } catch (...) { return -2; } }
template <class T, class U> int one_of(T v) { try { throw v; } catch (U) { return 1; } catch (T) { return 2; } }
template <class T> struct G { int go(T *p) try { throw p; } catch (T *q) { return *q; } };
int main() {
  P("ref", by_ref<E>(3), by_ref<E>(0)); P("derived", by_ref<F>(9)); P("value", by_value<E>(1));
  P("one", one_of<int, long>(3), one_of<int, int>(3)); int x = 8; P("G", G<int>().go(&x));
}
