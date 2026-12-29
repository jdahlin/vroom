// A variable of a deduced type that a call's result becomes: its destructor
// is instantiated, also where the function called is a later member of a
// local class in a function template, whose return type nothing completed
// before the call (llvm-jitlink's readWaitingOnGraphOpsFromBuffer).
extern "C" int printf(const char *, ...);

template <class T> struct Result {
    T value;
    Result(T v) : value(v) {}
    ~Result() { printf("~%d\n", static_cast<int>(value)); }
};
template <class T> int parse(T n)
{
    struct Parser {
        int next(T n)
        {
            auto r = element(n);
            return static_cast<int>(r.value) + 1;
        }
        static Result<T> element(T n) { return n; }
    };
    Parser p;
    return p.next(n);
}
int main()
{
    printf("%d\n", parse<long>(3));
    printf("%d\n", parse<short>(5));
    return 0;
}
