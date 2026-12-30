//% requires arch=x86_64
// The headers read numbers at any address: that says nothing of the program's own `int` and `double`, whose types are
// deduced from their members (Stockfish's feature transformer).
#include <x86intrin.h>

struct Table {
    alignas(64) int numbers[2][8];
    double fraction;
};

int main()
{
    Table table = {{{9, 8}, {1, 2}}, 0.5};
    const auto &numbers = table.numbers;
    const auto half = (numbers[0][0] - numbers[1][0]) / 2;
    const auto &fraction = table.fraction;
    float unaligned[2] = {0, 1};
    char *odd = reinterpret_cast<char *>(unaligned) + 1;
    _mm_storeu_si32(odd, _mm_set1_epi32(half));
    return _mm_cvtsi128_si32(_mm_loadu_si32(odd)) == 4 && fraction == 0.5 ? 0 : 1;
}
