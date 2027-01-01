// #embed in C++ (P1967R14 (C++26)): "a comma-delimited list of
// integral-constant-expressions", whichever way the compiler reads it: as the
// one clause of an array of characters, among other clauses, as the elements
// of other types, and where no braces are.  clang takes a byte over 127 for a
// char: no narrowing.
//% flags -std=c++26

using size_t = decltype(sizeof 0);
extern "C" void *malloc(size_t);
void *operator new[](size_t n) { return malloc(n); }

const char plain[] = {
#embed "embed-bytes.bin"
};
const signed char with_sign[] = {
#embed "embed-bytes.bin"
};
constexpr unsigned char without_sign[] {
#embed "embed-bytes.bin"
};
const unsigned char longer[300] = {
#embed "embed-bytes.bin"
};
const char terminated[] = {
#embed "embed-bytes.bin"
    , 0};
const char amid[] = {1, 2,
#embed "embed-bytes.bin" limit(200)
                     , 3};
const unsigned char twice[] = {
#embed "embed-bytes.bin"
    ,
#embed "embed-bytes.bin"
};
const int numbers[] = {
#embed "embed-bytes.bin"
};
const unsigned char around[] = {
#embed "embed-bytes.bin" prefix(7, ) suffix(, 9)
};
const unsigned char one[] = {
#embed "embed-bytes.bin" limit(1)
};
struct Held {
    int before;
    unsigned char bytes[256];
    int after;
};
constexpr Held held = {5,
                       {
#embed "embed-bytes.bin"
                       },
                       6};
const Held elided = {5,
#embed "embed-bytes.bin"
                     , 6};
static_assert(sizeof plain == 256 && sizeof with_sign == 256);
static_assert(sizeof without_sign == 256 && sizeof terminated == 257);
static_assert(sizeof amid == 203 && sizeof twice == 512);
static_assert(sizeof numbers == 256 * sizeof(int) && sizeof around == 258);
static_assert(sizeof one == 1);
static_assert(without_sign[0] == 0 && without_sign[255] == 255);
static_assert(held.bytes[200] == 200 && held.after == 6);

template <typename T> int sum_of()
{
    T values[] = {
#embed "embed-bytes.bin"
    };
    int sum = 0;
    for (T v : values)
        sum += static_cast<unsigned char>(v);
    return sum;
}

template <int... V> constexpr int added = (V + ...);
constexpr int argument_sum = added<
#embed "embed-bytes.bin" limit(20)
    >;
static_assert(argument_sum == 190);

int four(int a, int b, int c, int d) { return a * 1000 + b * 100 + c * 10 + d; }

struct FromFour {
    int value;
    FromFour(int a, int b, int c, int d) : value(four(a, b, c, d)) {}
};

#define PASS(...) __VA_ARGS__

int main()
{
    for (int i = 0; i < 256; i++) {
        if (static_cast<unsigned char>(plain[i]) != i ||
            static_cast<unsigned char>(with_sign[i]) != i ||
            without_sign[i] != i || longer[i] != i || numbers[i] != i ||
            static_cast<unsigned char>(terminated[i]) != i || twice[i] != i ||
            twice[256 + i] != i || around[1 + i] != i || held.bytes[i] != i ||
            elided.bytes[i] != i)
            return 1;
    }
    for (int i = 256; i < 300; i++)
        if (longer[i])
            return 2;
    if (terminated[256] || amid[0] != 1 || amid[1] != 2 || amid[2] ||
        static_cast<unsigned char>(amid[201]) != 199 || amid[202] != 3)
        return 3;
    if (around[0] != 7 || around[257] != 9 || elided.before != 5 ||
        elided.after != 6 || one[0])
        return 4;
    if (sum_of<char>() != 32640 || sum_of<unsigned char>() != 32640 ||
        sum_of<int>() != 32640)
        return 5;
    if (four(
#embed "embed-bytes.bin" limit(4)
            ) != 123)
        return 6;
    FromFour made{
#embed "embed-bytes.bin" limit(4)
    };
    if (made.value != 123)
        return 7;
    unsigned char local[] = {
#embed "embed-bytes.bin"
    };
    local[3] = 0;
    if (local[2] != 2 || local[255] != 255)
        return 8;
    auto *allocated = new unsigned char[]{
#embed "embed-bytes.bin"
    };
    if (allocated[0] || allocated[255] != 255)
        return 9;
    int comma = (
#embed "embed-bytes.bin" limit(9)
    );
    if (comma != 8)
        return 10;
    return 0;
}
