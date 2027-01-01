#include <cassert>
#include <cctype>
#include <cerrno>
#include <cfenv>
#include <cfloat>
#include <cinttypes>
#include <climits>
#include <clocale>
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cuchar>
#include <cwchar>
#include <cwctype>
#include <math.h>
#include <stdlib.h>
static int bad;
#define CHECK(...) ((__VA_ARGS__) ? (void)0 : (void)(bad++, std::printf("line %d: %s\n", __LINE__, #__VA_ARGS__)))
struct Real { operator double() const { return 4; } };
int main()
{
    static_assert(__is_same(decltype(std::sin(1.0f)), float) && __is_same(decltype(sqrt(2)), double) && __is_same(decltype(std::pow(2.0f, 3)), double) && __is_same(decltype(std::pow(2.0f, 3.0f)), float) && __is_same(decltype(std::atan2(1.0f, 1.0L)), long double) && __is_same(decltype(std::abs(1.0f)), float) && __is_same(decltype(std::abs(1L)), long) && alignof(std::max_align_t) == 16);
    CHECK(std::sqrt(16) == 4 && std::sqrt(16.0f) == 4 && sqrt(Real()) == 2 && std::abs(-2.5) == 2.5 && abs(-3) == 3 && std::abs(-3LL) == 3 && std::floor(-1.5f) == -2 && std::lround(2.5) == 3 && std::fma(2, 3.0, 1) == 7 && std::hypot(2, 3, 6) == 7 && std::fmax(1, 2.5f) == 2.5);
    int e = 0;
    double w = 0;
    CHECK(std::frexp(8.0f, &e) == 0.5f && e == 4 && std::modf(2.5, &w) == 0.5 && w == 2 && std::ldexp(1.0f, 3) == 8);
    CHECK(std::isnan(NAN) && !std::isnan(1) && std::isinf(-HUGE_VAL) && std::signbit(-0.0) && std::fpclassify(0.0) == FP_ZERO && isfinite(1.0f) && std::isless(1, 2.0));
    double (*f)(double) = std::cos;
    float (*g)(float) = std::cos;
    CHECK(f(0) == 1 && g(0) == 1 && std::cosf(0) == 1);
    CHECK(std::strlen("abc") == 3 && std::atoi("12") == 12 && std::div(7L, 2L).quot == 3 && std::strtoull("77", nullptr, 8) == 63 && std::isdigit('5') && std::toupper('a') == 'A' && std::wcslen(L"ab") == 2 && INT_MAX == 2147483647 && DBL_DIG == 15 && std::uint8_t(300) == 44 && std::memcmp("a", "b", 1) < 0);
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%" PRId64, std::int64_t(5));
    CHECK(!std::strcmp(buffer, "5") && M_PI > 3.14 && std::time(nullptr) > 0);
    std::byte b{1};
    CHECK(std::to_integer<int>(b << 2) == 4);
#if __cplusplus >= 202002L
    static_assert(std::lerp(1.0, 3.0, 0.5) == 2);
#endif
    return bad;
}
