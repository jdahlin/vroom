// [lex.ext]/2 with [namespace.udir]/6: a user-defined literal whose literal
// operators are found in two inline namespaces a using-directive nominates
// (libc++'s string_literals and chrono_literals operator""s: llvm's
// OpenMPDirectiveNameParserTest, using namespace std; "bad"s), one overload
// set
typedef decltype(sizeof 0) size_t;
namespace lib {
struct str {
    const char *p;
    size_t n;
};
struct secs {
    unsigned long long v;
};
inline namespace literals {
inline namespace string_literals {
inline str operator""_s(const char *p, size_t n) { return {p, n}; }
} // namespace string_literals
} // namespace literals
inline namespace literals {
inline namespace chrono_literals {
inline secs operator""_s(unsigned long long v) { return {v}; }
} // namespace chrono_literals
} // namespace literals
} // namespace lib

namespace {
using namespace lib;
int use()
{
    str a = "bad"_s;
    secs b = 4_s;
    return (int)a.n + (int)b.v;
}
} // namespace

int main() { return use() - 7; }
