// [temp.arg.explicit]/4, [temp.names]/3: a static member function template's
// template-id named through an object without a call, as an argument.
struct G {
    template <int K> static bool IsRef(int x) { return x == K; }
    template <class T> static int size_of(int) { return sizeof(T); }
};

template <class P> int use(P p, const G &) { return p(3); }

int through(const G &g)
{
    return use(g.IsRef<3>, g);
}

int main()
{
    G g;
    G *pg = &g;
    if (!through(g))
        return 1;
    if (use(pg->IsRef<4>, g))
        return 2;
    bool (*fp)(int) = g.IsRef<3>;
    if (!fp(3))
        return 3;
    if (use(g.size_of<long>, g) != static_cast<int>(sizeof(long)))
        return 4;
    return 0;
}
