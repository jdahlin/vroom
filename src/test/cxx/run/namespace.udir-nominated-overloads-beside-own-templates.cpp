// [namespace.udir]/2, [over.match.oper]/3.2, [temp.over]/1: a namespace
// whose using-directive nominates a namespace declaring operator<< too
// keeps its own operator<< templates and functions usable; a call finds
// both sets (LLVM: namespace llvm { using namespace sampleprof; } beside
// llvm's operator<< templates and functions).

struct stream {
    int sum = 0;
};

namespace outer {
namespace prof {
struct sample {
    int v;
};
inline stream &operator<<(stream &s, const sample &x)
{
    s.sum += 100 * x.v;
    return s;
}
} // namespace prof
using namespace prof;

template <class T> struct boxed {
    T v;
};
template <class T> stream &operator<<(stream &s, const boxed<T> &b)
{
    s.sum += 10 * b.v;
    return s;
}
struct cost {
    int v;
};
inline stream &operator<<(stream &s, const cost &c)
{
    s.sum += c.v;
    return s;
}

template <class T> void print(stream &s, const T &x) { s << x; }
} // namespace outer

int main()
{
    stream s;
    outer::print(s, outer::cost{1});
    outer::print(s, outer::boxed<int>{2});
    outer::print(s, outer::prof::sample{3});
    s << outer::cost{4};
    if (s.sum != 1 + 20 + 300 + 4)
        return 1;
    return 0;
}
