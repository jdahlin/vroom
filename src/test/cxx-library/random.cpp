// <random>: each engine's 10000th number as [rand.predef] gives it, and the distributions' means and spreads.
#include <random>
#include <sstream>
#include <type_traits>
#include <vector>

static int failures;
#define CHECK(x) ((x) ? 0 : (++failures, __builtin_printf("%d: %s\n", __LINE__, #x)))

template <class E> static unsigned long long at_10000()
{
    E e;
    e.discard(9999);
    return e();
}
template <class E> static bool is_written_and_read()
{
    E e(7), f;
    e.discard(1001);
    std::stringstream s;
    s << std::hex << e;
    s >> f;
    return e == f && !(e != f) && e() == f() && (e(), e != f);
}
// within a hundredth of the mean and a few of the variance, for a fixed seed
template <class D> static bool is_like(D d, double mean, double variance)
{
    std::mt19937 g(11);
    const int n = 200000;
    double sum = 0, squares = 0;
    for (int i = 0; i < n; ++i) {
        const double x = static_cast<double>(d(g));
        if (x < static_cast<double>(d.min()) || x > static_cast<double>(d.max()))
            return false;
        sum += x;
        squares += (x - mean) * (x - mean);
    }
    const double m = sum / n, v = squares / n, s = __builtin_sqrt(variance);
    std::stringstream text;
    text << d;
    D e;
    text >> e;
    const bool good = __builtin_fabs(m - mean) < 0.015 * s + 1e-9 && __builtin_fabs(v - variance) < 0.06 * variance + 1e-9 && e == d && e.param() == d.param();
    if (!good)
        __builtin_printf("mean %g for %g, variance %g for %g, read %d\n", m, mean, v, variance, int(e == d));
    return good;
}

int main()
{
    CHECK(at_10000<std::minstd_rand0>() == 1043618065);
    CHECK(at_10000<std::minstd_rand>() == 399268537);
    CHECK(at_10000<std::mt19937>() == 4123659995);
    CHECK(at_10000<std::mt19937_64>() == 9981545732273789042u);
    CHECK(at_10000<std::ranlux24_base>() == 7937952);
    CHECK(at_10000<std::ranlux48_base>() == 61839128582725);
    CHECK(at_10000<std::ranlux24>() == 9901578);
    CHECK(at_10000<std::ranlux48>() == 249142670248501);
    CHECK(at_10000<std::knuth_b>() == 1112339016);
    CHECK(is_written_and_read<std::minstd_rand>() && is_written_and_read<std::mt19937>() && is_written_and_read<std::mt19937_64>());
    CHECK(is_written_and_read<std::ranlux24>() && is_written_and_read<std::ranlux48_base>() && is_written_and_read<std::knuth_b>());
    using Bits = std::independent_bits_engine<std::minstd_rand, 17, unsigned>;
    CHECK(is_written_and_read<Bits>() && Bits::max() == 131071);

    std::seed_seq q{1, 2, 3, 4, 5};
    std::vector<unsigned> made(5);
    q.generate(made.begin(), made.end());
    unsigned same[5];
    q.generate(same, same + 5);
    CHECK(q.size() == 5 && made == std::vector<unsigned>(same, same + 5));
    std::mt19937 a(q), b(q);
    std::minstd_rand c(q);
    CHECK(a == b && a() == b() && c() != 0);
    std::random_device device;
    CHECK(device() != device() || device() != device());
    static_assert(std::mt19937::min() == 0 && std::mt19937::max() == 0xffffffff && std::is_same_v<std::mt19937_64::result_type, std::uint_fast64_t>);

    CHECK(is_like(std::uniform_int_distribution<>(-5, 5), 0, 10));
    CHECK(is_like(std::uniform_int_distribution<long long>(0, 1LL << 40), 0x1p39, 0x1p80 / 12));
    CHECK(is_like(std::uniform_int_distribution<unsigned long>(), 0x1p63, 0x1p128 / 12));
    CHECK(is_like(std::uniform_real_distribution<float>(1, 3), 2, 1.0 / 3));
    CHECK(is_like(std::bernoulli_distribution(0.3), 0.3, 0.21));
    CHECK(is_like(std::binomial_distribution<>(20, 0.2), 4, 3.2));
    CHECK(is_like(std::binomial_distribution<>(1000, 0.7), 700, 210));
    CHECK(is_like(std::geometric_distribution<>(0.25), 3, 12));
    CHECK(is_like(std::negative_binomial_distribution<>(5, 0.5), 5, 10));
    CHECK(is_like(std::poisson_distribution<>(3.5), 3.5, 3.5));
    CHECK(is_like(std::poisson_distribution<long>(250), 250, 250));
    CHECK(is_like(std::exponential_distribution<>(2), 0.5, 0.25));
    CHECK(is_like(std::gamma_distribution<>(3, 2), 6, 12));
    CHECK(is_like(std::gamma_distribution<>(0.5, 1), 0.5, 0.5));
    CHECK(is_like(std::weibull_distribution<>(2, 1), 0.886227, 0.214602));
    CHECK(is_like(std::extreme_value_distribution<>(0, 1), 0.577216, 1.644934));
    CHECK(is_like(std::normal_distribution<>(5, 2), 5, 4));
    CHECK(is_like(std::lognormal_distribution<>(0, 0.25), 1.031743, 0.068654));
    CHECK(is_like(std::chi_squared_distribution<>(4), 4, 8));
    CHECK(is_like(std::fisher_f_distribution<>(10, 30), 1.071429, 0.335596));
    CHECK(is_like(std::student_t_distribution<>(12), 0, 1.2));
    CHECK(is_like(std::discrete_distribution<>{1, 2, 1}, 1, 0.5));
    const double ends[] = {0, 1, 3}, weights[] = {1, 1}, heights[] = {0, 1, 0};
    CHECK(is_like(std::piecewise_constant_distribution<>(ends, ends + 3, weights), 1.25, 0.770833));
    CHECK(is_like(std::piecewise_linear_distribution<>(ends, ends + 3, heights), 1.333333, 0.388889));
    std::cauchy_distribution<> cauchy(0, 1);
    int inside = 0;
    for (int i = 0; i < 100000; ++i)
        inside += __builtin_fabs(cauchy(a)) < 1;
    CHECK(inside > 49000 && inside < 51000);
    std::minstd_rand0 narrow;
    int seen[6] = {};
    for (int i = 0; i < 60000; ++i)
        ++seen[std::uniform_int_distribution<>(0, 5)(narrow)];
    for (const int n : seen)
        CHECK(n > 9600 && n < 10400);
    return failures != 0;
}
