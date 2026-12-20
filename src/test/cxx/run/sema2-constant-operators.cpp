/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: the operators in constant expressions ([expr.const]): constexpr
   and const integral variables folded at compile time, static
   initializers emitted with their values; the exit
   status is a sum of them (clang: 83). */
constexpr int product = 6 * 7;
constexpr int quotient = -7 / 2;
constexpr int remainder = -7 % 2;
constexpr unsigned wrapped = 0u - 1u;
constexpr int shifted = (1 << 4) >> 2;
constexpr bool ordered = 1 < 2;
const int combined = product + quotient * remainder;
long long wide = 1LL << 40;
constexpr int negated = -(5 - 9);
constexpr int complement = ~0 & 15;
constexpr int compared = (2 > 1) + (2 <= 1) + (3 >= 3) + (4 != 4) + (5 ^ 1);
constexpr int plus = +3;
constexpr unsigned long long mixed = -1LL + 1UL;
int static_value = (combined - 4) | 1;
int high(unsigned v)
{
    return v >> 28;
}
int top(long long v)
{
    return v >> 40;
}
int main()
{
    return combined + shifted + high(wrapped) + top(wide) +
           negated + complement + static_value + ordered + compared + plus +
           top(mixed) - 52;
}
