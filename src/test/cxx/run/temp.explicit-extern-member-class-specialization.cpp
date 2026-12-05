// [temp.explicit]/10: extern template names the members instantiated from the
// template; an explicitly specialized member class (LLVM's
// InnerAnalysisManagerProxy<...>::Result) is not one: its inline destructor
// is emitted where used, or the program does not link.
extern "C" int printf(const char *, ...);
int cleared;
template <typename T> struct Proxy {
    struct Result {
        ~Result() {}
    };
    static int f() { return 1; }
};
template <> struct Proxy<int>::Result {
    int *p;
    ~Result() { ++*p; }
};
extern template struct Proxy<int>;
int main()
{
    {
        Proxy<int>::Result r{&cleared};
    }
    printf("%d\n", cleared);
    return cleared != 1;
}
