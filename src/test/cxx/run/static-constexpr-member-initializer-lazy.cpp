// The implicit instantiation of a class does not instantiate a constexpr
// static data member's initializer (clang does it at the first use): an
// ill-formed one in a specialization nothing uses is no error (libc++'s
// basic_format_string<wchar_t, ...> considered by overload resolution).
template <class T> struct Checked {
    static constexpr int value = [] {
        static_assert(sizeof(T) == 1, "only for one-byte types");
        return 1;
    }();
};

struct Names {
    template <class T>
    Names(const Checked<T> &) {}
    Names(int) {}
};

static int pick(Names) { return 1; }
static int pick(const Checked<long> &) { return 2; }

int main()
{
    // pick(Checked<long>&) names the class, whose member is never used
    Checked<char> ok;
    (void)ok;
    return Checked<char>::value - 1;
}
