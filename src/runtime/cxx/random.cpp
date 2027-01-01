// <random>: seeds, the system's numbers, and what the distributions make of uniform ones.
#include <algorithm>
#include <errno.h>
#include <math.h>
#include <random>
#include <sys/random.h>
#include <system_error>

namespace std
{
inline namespace __v1
{

// [rand.util.seedseq]/8, whose names these are
void seed_seq::__fill(uint_least32_t *b, size_t n) const
{
    if (!n)
        return;
    const size_t s = __v.size();
    const size_t t = n >= 623  ? 11
                     : n >= 68 ? 7
                     : n >= 39 ? 5
                     : n >= 7  ? 3
                               : (n - 1) / 2;
    const size_t p = (n - t) / 2, q = p + t;
    const size_t m = s + 1 > n ? s + 1 : n;
    for (size_t i = 0; i != n; ++i)
        b[i] = 0x8b8b8b8b;
    for (size_t k = 0; k != m; ++k) {
        const uint_least32_t x = b[k % n] ^ b[(k + p) % n] ^ b[(k + n - 1) % n];
        const uint_least32_t r1 = 1664525u * (x ^ (x >> 27));
        const uint_least32_t r2 =
            r1 + static_cast<uint_least32_t>(k == 0   ? s
                                             : k <= s ? k % n + __v[k - 1]
                                                      : k % n);
        b[(k + p) % n] += r1;
        b[(k + q) % n] += r2;
        b[k % n] = r2;
    }
    for (size_t k = m; k != m + n; ++k) {
        const uint_least32_t x = b[k % n] + b[(k + p) % n] + b[(k + n - 1) % n];
        const uint_least32_t r3 = 1566083941u * (x ^ (x >> 27));
        const uint_least32_t r4 = r3 - static_cast<uint_least32_t>(k % n);
        b[(k + p) % n] ^= r3;
        b[(k + q) % n] ^= r4;
        b[k % n] = r4;
    }
}

// [rand.device]: the names that other libraries take for the same source
random_device::random_device(const string &name)
{
    if (name != "default" && name != "/dev/urandom" && name != "/dev/random" &&
        name != "getrandom")
        __throw_system_error(ENOENT, "random_device");
}
unsigned random_device::operator()()
{
    unsigned x;
    while (getrandom(&x, sizeof x, 0) != sizeof x)
        if (errno != EINTR)
            __throw_system_error(errno, "random_device");
    return x;
}

double __power(double x, double y)
{
    return ::pow(x, y);
}
double __exponential_of(double x)
{
    return ::exp(x);
}
double __logarithm(double x)
{
    return ::log(x);
}
double __root(double x)
{
    return ::sqrt(x);
}

static double positive(__uniform u)
{
    double x;
    do
        x = u();
    while (x == 0);
    return x;
}
double __draw_exponential(__uniform u)
{
    return -::log(positive(u));
}
// G. Marsaglia's polar method, which makes two at a time
double __draw_normal(__uniform u, double &kept, bool &is_kept)
{
    if (is_kept) {
        is_kept = false;
        return kept;
    }
    double x, y, s;
    do {
        x = 2 * u() - 1;
        y = 2 * u() - 1;
        s = x * x + y * y;
    } while (s >= 1 || s == 0);
    const double f = ::sqrt(-2 * ::log(s) / s);
    kept = y * f;
    is_kept = true;
    return x * f;
}
// G. Marsaglia and W. W. Tsang, "A simple method for generating gamma variables" (2000)
double __draw_gamma(__uniform u, double alpha)
{
    double scale = 1;
    if (alpha < 1) {
        scale = ::pow(positive(u), 1 / alpha);
        alpha += 1;
    }
    const double d = alpha - 1.0 / 3, c = 1 / ::sqrt(9 * d);
    double kept = 0;
    bool is_kept = false;
    for (;;) {
        const double x = __draw_normal(u, kept, is_kept);
        double v = 1 + c * x;
        if (v <= 0)
            continue;
        v = v * v * v;
        if (::log(positive(u)) < x * x / 2 + d - d * v + d * ::log(v))
            return d * v * scale;
    }
}
double __draw_geometric(__uniform u, double p)
{
    return ::floor(::log(positive(u)) / ::log1p(-p));
}
double __draw_cauchy(__uniform u)
{
    return ::tan(3.14159265358979323846 * (u() - 0.5));
}

static double log_factorial(double k)
{
    int sign;
    return ::lgamma_r(k + 1, &sign);
}
// W. Hoermann, "The transformed rejection method for generating Poisson random variables" (1993), PTRS
double __draw_poisson(__uniform u, double mean)
{
    if (!(mean > 0))
        return 0;
    if (mean < 10) {
        const double end = ::exp(-mean);
        double k = 0;
        for (double x = u(); x > end; x *= u())
            ++k;
        return k;
    }
    const double b = 0.931 + 2.53 * ::sqrt(mean), a = -0.059 + 0.02483 * b;
    const double r = 0.9277 - 3.6224 / (b - 2), log_mean = ::log(mean);
    const double inverse = 1.1239 + 1.1328 / (b - 3.4);
    for (;;) {
        const double x = u() - 0.5, v = positive(u), s = 0.5 - ::fabs(x);
        const double k = ::floor((2 * a / s + b) * x + mean + 0.43);
        if (s >= 0.07 && v <= r)
            return k;
        if (k < 0 || (s < 0.013 && v > s))
            continue;
        if (::log(v * inverse / (a / (s * s) + b)) <=
            k * log_mean - mean - log_factorial(k))
            return k;
    }
}
// W. Hoermann, "The generation of binomial random variates" (1993), BTRS; few are counted from 0
double __draw_binomial(__uniform u, double t, double p)
{
    if (p > 0.5)
        return t - __draw_binomial(u, t, 1 - p);
    if (!(p > 0) || !(t > 0))
        return 0;
    const double q = 1 - p;
    if (t * p < 10) {
        // how far apart the successes are
        const double l = ::log1p(-p);
        double k = 0, at = 0;
        for (;;) {
            at += ::floor(::log(positive(u)) / l) + 1;
            if (at > t)
                return k;
            ++k;
        }
    }
    const double spread = ::sqrt(t * p * q);
    const double b = 1.15 + 2.53 * spread;
    const double a = -0.0873 + 0.0248 * b + 0.01 * p, c = t * p + 0.5;
    const double r = 0.92 - 4.2 / b, alpha = (2.83 + 5.1 / b) * spread;
    const double odds = ::log(p / q), m = ::floor((t + 1) * p);
    const double h = log_factorial(m) + log_factorial(t - m);
    for (;;) {
        const double x = u() - 0.5, v = positive(u), s = 0.5 - ::fabs(x);
        const double k = ::floor((2 * a / s + b) * x + c);
        if (k < 0 || k > t)
            continue;
        if (s >= 0.07 && v <= r)
            return k;
        if (::log(v * alpha / (a / (s * s) + b)) <=
            h - log_factorial(k) - log_factorial(t - k) + (k - m) * odds)
            return k;
    }
}

void __sums_of(vector<double> &w)
{
    double all = 0;
    for (double &x : w)
        x = all += x;
    for (double &x : w)
        x /= all;
}
size_t __place_of(const vector<double> &sums, double u) noexcept
{
    const auto at = upper_bound(sums.begin(), sums.end() - 1, u);
    return static_cast<size_t>(at - sums.begin());
}

} // namespace __v1
} // namespace std
