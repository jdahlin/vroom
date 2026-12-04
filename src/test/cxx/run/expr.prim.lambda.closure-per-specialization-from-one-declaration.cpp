/* [expr.prim.lambda.closure]/1: the lambda-expression of a class template's
   member is a closure type per specialization.  Map<int, Summary>::keys()
   and Map<int, long>::keys(), both instantiated from one declaration (a
   member function defined in its class, a namespace-scope variable's
   initializer), kept one closure for both: Mapped<...>::call then passed a
   Pair<int, long> to the Pair<int, Summary> lambda, through Pair's
   converting constructor template (LLVM's DenseMap keys() and DenseMapPair,
   llvm-remarkutil's RemarkSummary.cpp) */
extern "C" int printf(const char *, ...);

template <typename K, typename V> struct Pair {
    K first;
    V second;
    Pair() : first(), second() {}
    template <typename U1, typename U2>
    Pair(const Pair<U1, U2> &P) : first(P.first), second(P.second)
    {
    }
};

template <typename F> struct Mapped {
    F f;
    template <typename T> auto call(const T &t) { return f(t); }
};
template <typename F> Mapped<F> map_range(F f)
{
    return Mapped<F>{f};
}

template <typename K, typename V> struct Map {
    using Bucket = Pair<K, V>;
    Bucket b;
    auto keys()
    {
        return map_range([](const Bucket &P) { return P.first; });
    }
};

struct Summary {
    Map<int, long> stats;
};
Map<int, Summary> callees;

struct Report {
    int emit()
    {
        return callees.keys().call(callees.b) * 10 +
               callees.b.second.stats.keys().call(callees.b.second.stats.b);
    }
};

Map<char, Summary> others;
int both = others.keys().call(others.b) * 10 +
           others.b.second.stats.keys().call(others.b.second.stats.b);

int main()
{
    callees.b.first = 4;
    callees.b.second.stats.b.first = 5;
    Report r;
    printf("%d %d\n", r.emit(), both);
    return 0;
}
