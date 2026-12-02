/* cxx-run-flags: -std=c++20 */
/* [temp.alias], [dcl.type.simple]: an alias template whose template
   parameters all have default arguments, named without an argument list
   where a type is wanted, is the alias with the defaults (as clang takes
   it): V8's `SimdShuffle::ShuffleArray shuffle_bytes;`. */
template <class T, unsigned long N> struct Array {
    T items[N];
    T &operator[](unsigned long i) { return items[i]; }
};

template <unsigned long N = 16>
using Bytes = Array<unsigned char, N>;

struct Shuffle {
    template <unsigned long N = 8>
    using Half = Array<unsigned char, N>;
};

static int fill()
{
    Bytes b;
    b[15] = 3;
    Shuffle::Half h;
    h[7] = 4;
    return static_cast<int>(sizeof(b)) * 100 + static_cast<int>(sizeof(h)) * 10 +
           b[15] + h[7] - 1600 - 80;
}

int main()
{
    return fill() == 7 ? 0 : 1;
}
