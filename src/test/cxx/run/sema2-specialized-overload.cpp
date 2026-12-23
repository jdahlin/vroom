/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]/1: an explicit specialization of one overloaded function template leaves the other's specialization with the same arguments implicitly instantiated */
struct Register {
    int code;
};
struct Immediate {
    int value;
};
template <int order> int store(Register r) { return r.code + order; }
template <int order> int store(Immediate i);
template <> int store<1>(Immediate i) { return i.value * 10; }
template <int order, class V> int emit(V v) { return store<order>(v); }
struct Assembler {
    template <int order> constexpr int move(Register r) { return r.code - order; }
    template <int order> int move(Immediate i);
};
template <> int Assembler::move<1>(Immediate i) { return i.value * 100; }
int main()
{
    static_assert(Assembler().move<1>(Register{5}) == 4);
    return !(emit<1>(Register{2}) == 3 && emit<1>(Immediate{2}) == 20 && emit<2>(Register{2}) == 4 &&
             Assembler().move<1>(Immediate{2}) == 200);
}
