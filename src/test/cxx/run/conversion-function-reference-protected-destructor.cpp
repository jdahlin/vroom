/* [class.temporary]: a conversion function returning a reference makes no
   result object, so the referred class's protected destructor does not
   matter (gtest's ConvertibleTo<const T &> with llvm's Value) */
struct os {
    int operator<<(int) { return 1; }
    int operator<<(const void *) { return 2; }
};
struct value {
    int v = 5;
protected:
    ~value() = default;
};
struct inst : value {};
int operator<<(os &, const value &x) { return x.v; }
template <class T> T &&dv();
template <class T> struct conv {
    operator T() { static inst i; return i; }
};
template <class T, class = void> struct sw { static constexpr int v = 0; };
template <class T>
struct sw<T, decltype((void)(dv<os &>() << conv<const T &>()))> {
    static constexpr int v = 1;
};
int main()
{
    os o;
    return sw<value>::v + sw<inst>::v == 2 && (o << conv<const value &>()) == 5
               ? 0
               : 1;
}
