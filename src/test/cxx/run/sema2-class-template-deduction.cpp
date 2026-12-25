/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.match.class.deduct], [dcl.type.class.deduct], [temp.deduct.guide]:
   the class deduced is seen by which specialization's value() answers */
extern "C" int printf(const char *, ...);
template <class T> struct Named;
template <> struct Named<int> { static constexpr const char *is = "int"; };
template <> struct Named<long> { static constexpr const char *is = "long"; };
template <> struct Named<char> { static constexpr const char *is = "char"; };
template <> struct Named<double> { static constexpr const char *is = "double"; };
template <> struct Named<const char *> { static constexpr const char *is = "const char *"; };

template <class T> struct Box {
    T held;
    Box(T v) : held(v) {}
    Box(T a, T b) : held(a + b) {}
    template <class U> Box(U u, int, int) : held(static_cast<T>(u)) {}
    const char *is() const { return Named<T>::is; }
};
template <class U> Box(U, int, int) -> Box<U>;
Box(char) -> Box<long>;

/* constructors of a pack, a member type, a default argument */
template <class T, class A = int> struct Pair {
    using value = T;
    T first; A second;
    Pair(value *p, A a = A()) = delete;
    Pair(const T &f, const A &a) : first(f), second(a) {}
    Pair(T f) : first(f), second(3) {}
    const char *is() const { return Named<A>::is; }
};
template <class... Ts> struct Count {
    int n;
    Count(Ts...) : n(sizeof...(Ts)) {}
};

/* the copy deduction candidate */
template <class T> struct Wrap { T w; explicit Wrap(T t) : w(t) {} int depth() { return 1; } };

/* aggregates (C++20) */
template <class T, class U> struct Agg { T a; U b; };
template <class T, int N> struct Arr { T v[N]; int size() { return N; } };
struct In { int x, y; };
template <class T> struct Nest { In in; T t; };
template <class... Fs> struct Overloads : Fs... { using Fs::operator()...; };
template <class... Fs> Overloads(Fs...) -> Overloads<Fs...>;

/* constraints of a constructor and of the class */
template <class T> concept Wide = sizeof(T) == 8;
template <class T> struct Con {
    int which;
    Con(T) requires Wide<T> : which(1) {}
    Con(T, int = 0) requires(!Wide<T>) : which(2) {}
};

/* an iterator pair, as the standard's containers have */
template <class It> struct Traits;
template <class T> struct Traits<T *> { using value = T; };
template <class T> struct Seq {
    int n; T sum;
    template <class It> Seq(It b, It e) : n(0), sum() { for (; b != e; ++b) { n++; sum += *b; } }
};
template <class It> Seq(It, It) -> Seq<typename Traits<It>::value>;

template <class T> auto boxed(T t) { Box b(t); return b; }
template <class T> auto conv(T t) { return Box(t, t).held; }
template <class T> int aggregate(T t) { Agg g{t, 2.5}; return g.a + (int)g.b; }

Box global(2.5);
int main()
{
    Box a(1), b = 2;
    Box c('c');
    Box d("x");
    Box e(1.5, 0, 0);
    printf("%s %s %s %s %s %s\n", a.is(), b.is(), c.is(), d.is(), e.is(), global.is());
    Pair p(1.5);
    Pair q(1, 2L);
    printf("%s %d %s\n", p.is(), p.second, q.is());
    printf("%d %d %d\n", Count().n, Count(1).n, Count{1, 'c', 2.0}.n);
    Wrap w(1); Wrap w2(w); Wrap w3{w2};
    printf("%d %d\n", w2.w, w3.w);
    Agg g{1, 'c'}; Agg h(2.5, 3);
    printf("%d %d %d %d\n", (int)sizeof g, g.b, (int)sizeof h, h.b);
    Arr r{{1, 2, 3}}; 
    Nest n{1, 2, 'x'};
    printf("%d %d %c\n", r.size(), n.in.y, n.t);
    Overloads o{[](int) { return 1; }, [](const char *) { return 2; }};
    printf("%d %d\n", o(1), o("s"));
    printf("%d %d\n", Con(1L).which, Con(1).which);
    int data[] = {1, 2, 3};
    Seq s(data, data + 3);
    printf("%d %d\n", s.n, s.sum);
    auto *heap = new Box(7L);
    printf("%s %ld\n", heap->is(), heap->held);
    delete heap;
    printf("%s %d %d\n", boxed('q').is(), conv(4), aggregate(5));
    const Box k(3), k2(4);
    printf("%d\n", k.held + k2.held);
}
