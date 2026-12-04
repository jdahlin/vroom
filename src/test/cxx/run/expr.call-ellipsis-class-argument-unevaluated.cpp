/* [expr.call]/12: only a potentially-evaluated argument of class type
   passed for an ellipsis is conditionally-supported; in an operand of
   decltype or sizeof a class that is not trivially copyable is fine
   (googlemock's HasStrictnessModifier: decltype(StrictnessModifierProbe(
   std::declval<const T &>())) with a mock class, LLVM's TestAsmPrinter.cpp) */
extern "C" int printf(const char *, ...);

struct true_type {
    static constexpr bool value = true;
};
struct false_type {
    static constexpr bool value = false;
};
template <typename T> T &&declval();

template <typename T> struct Nice : T {};

template <typename T> true_type probe(const Nice<T> &);
false_type probe(...);

template <typename T> constexpr bool has_modifier()
{
    return decltype(probe(declval<const T &>()))::value;
}

struct Mock {
    Mock() {}
    Mock(const Mock &) {}
    virtual ~Mock() {}
    int calls = 0;
};

int main()
{
    printf("%d %d %d\n", has_modifier<Mock>(), has_modifier<Nice<Mock>>(),
           int(sizeof(probe(declval<Mock>()))));
    return 0;
}
