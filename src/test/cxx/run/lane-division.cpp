// Vectors of unsigned 16-bit lanes divided, every quotient against the scalar division: by a
// constant known at once, by one that inlining finds (vir/pass/lane-division.cpp), and by a vector
// nothing is known of.
extern "C" int printf(const char *, ...);

using Words [[gnu::vector_size(16)]] = unsigned short;
using Long [[gnu::vector_size(32)]] = unsigned short;

template <class V> inline V quotient(const V &x, const V &y)
{
    return x / y;
}

static int wrong;

template <class V> static V dividends(unsigned from)
{
    V x = {};
    for (unsigned i = 0; i < sizeof(V) / 2; i++)
        x[i] = static_cast<unsigned short>(from + i);
    return x;
}

template <class V, unsigned D> [[gnu::noinline]] static void constant()
{
    const V by = V{} + static_cast<unsigned short>(D);
    for (unsigned x = 0; x < 0x10000; x += sizeof(V) / 2) {
        const V v = dividends<V>(x);
        const V found = quotient(v, by), known = v / static_cast<unsigned short>(D);
        for (unsigned i = 0; i < sizeof(V) / 2; i++)
            wrong += (found[i] != (x + i) / D) + (known[i] != (x + i) / D);
    }
}

template <unsigned... D> static void constants()
{
    (constant<Words, D>(), ...);
    (constant<Long, D>(), ...);
}

[[gnu::noinline]] static Words unknown(Words x, Words y)
{
    return x / y;
}

int main()
{
    constants<1, 2, 3, 5, 7, 10, 16, 127, 128, 255, 256, 257, 641, 1000, 10007, 32767, 32768,
              32769, 43691, 65534, 65535>();
    printf("%d\n", wrong);
    for (unsigned k = 0; k < 4000; k++) {
        Words x = {}, y = {};
        for (unsigned i = 0; i < 8; i++) {
            x[i] = static_cast<unsigned short>((k * 8 + i) * 40503u >> 3);
            y[i] = static_cast<unsigned short>((k * 8 + i) * 30011u >> (i + 2) | 1);
        }
        const Words z = unknown(x, y);
        for (unsigned i = 0; i < 8; i++)
            wrong += z[i] != x[i] / y[i];
    }
    printf("%d\n", wrong);
    return wrong != 0;
}
