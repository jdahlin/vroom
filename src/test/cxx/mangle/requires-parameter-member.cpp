// [abi:expressions]: T::name in a requires-clause, T the template's own type
// parameter: sr <template-param> <source-name>.
struct Desc {
    static constexpr bool kDeopt = false;
    static constexpr bool kContext = false;
};

template <class D>
    requires(!D::kContext && !D::kDeopt)
int run(int) { return 0; }

// MANGLE: _Z3runI4DescQaantsrT_8kContextntsrS1_6kDeoptEii
int f() { return run<Desc>(1); }
