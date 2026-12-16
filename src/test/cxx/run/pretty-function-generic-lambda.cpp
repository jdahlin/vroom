// __PRETTY_FUNCTION__ in a generic lambda's call operator specialization
// names its invented template parameters as clang does: the parameter's own
// name ("x:auto") or its place ("auto:1" for an unnamed one).
static bool same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

struct W {
    const char *seen = nullptr;
    template <class F> void run(F f) { f(1u); }
    void test()
    {
        run([this](auto) { seen = __PRETTY_FUNCTION__; });
    }
};

int main()
{
    const char *named = nullptr;
    auto g = [&named](auto x) { named = __PRETTY_FUNCTION__; };
    g(1u);
    if (!same(named,
              "auto main()::(lambda)::operator()(auto) const [x:auto = "
              "unsigned int]"))
        return 1;
    W w;
    w.test();
    if (!same(w.seen, "auto W::test()::(lambda)::operator()(auto) const "
                      "[auto:1 = unsigned int]"))
        return 2;
    return 0;
}
