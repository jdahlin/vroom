// <complex> [complex.numbers]
#include <assert.h>
#include <complex>
#include <iomanip>
#include <sstream>

using C = std::complex<double>;
using F = std::complex<float>;

static bool is_near(C x, C y)
{
    return std::abs(x - y) < 1e-12;
}

int main()
{
    constexpr C a(1, 2), b(3, -1);
    static_assert(a.real() == 1 && std::imag(a) == 2);
    static_assert(a + b == C(4, 1) && a - 1.0 == C(0, 2) && 1.0 - a == C(0, -2));
    assert(a * b == C(5, 5) && a * 2.0 == C(2, 4) && -a == C(-1, -2));
    assert(is_near(a / b, C(0.1, 0.7)) && is_near(1.0 / C(0, 1), C(0, -1)));
    assert(std::norm(a) == 5 && std::conj(a) == C(1, -2) && std::norm(3) == 9);
    assert(std::abs(C(3, 4)) == 5 && std::arg(C(0, 1)) > 1.57 &&
           std::arg(-1) > 3.14);
    assert(a == C(F(1, 2)) && a != 1.0);
    C c = F(1, 2); // no value is lost
    static_assert(!std::is_convertible_v<C, F> &&
                  std::is_constructible_v<F, C> &&
                  std::is_convertible_v<F, C>);
    c += 1.0;
    c *= F(0, 1);
    c /= C(0, 1);
    c -= F(1, 0);
    assert(is_near(c, a));
    c = 7;
    assert(c == 7.0);

    const C z(0.3, -0.4);
    assert(is_near(std::exp(std::log(z)), z));
    assert(is_near(std::sqrt(z) * std::sqrt(z), z));
    assert(is_near(std::sin(std::asin(z)), z) &&
           is_near(std::cos(std::acos(z)), z) &&
           is_near(std::tan(std::atan(z)), z));
    assert(is_near(std::sinh(std::asinh(z)), z) &&
           is_near(std::cosh(std::acosh(z)), z) &&
           is_near(std::tanh(std::atanh(z)), z));
    assert(is_near(std::pow(z, 2), z * z) && is_near(std::pow(z, z),
           std::exp(z * std::log(z))) && is_near(std::pow(2.0, C(3)), 8));
    assert(is_near(std::log10(C(1000)), 3) &&
           is_near(std::polar(2.0), 2) && std::proj(z) == z);
    static_assert(std::is_same_v<decltype(std::pow(F(), 2)), C>);
    static_assert(std::is_same_v<decltype(std::pow(F(), F())), F>);

    std::complex<int> n(2, 3);
    n *= std::complex<int>(0, 1);
    assert(n == std::complex<int>(-3, 2));

    std::ostringstream o;
    o << std::setw(9) << std::setfill('*') << a << b << n;
    assert(o.str() == "****(1,2)(3,-1)(-3,2)");
    std::istringstream i("(1,2) ( 3 ) 4.5 (1;2)");
    C p, q, r, s(9);
    i >> p >> q >> r;
    assert(i && p == a && q == 3.0 && r == 4.5);
    i >> s;
    assert(i.fail() && s == 9.0);
    std::wostringstream w;
    w << F(0.5f, 1);
    assert(w.str() == L"(0.5,1)");

    using namespace std::complex_literals;
    static_assert(1.0 + 2i == a && 2.0if == F(0, 2));
}
