// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [temp.inst]/3: a class template's implicit instantiation instantiates the
// definitions of its unscoped member enumerations, not of its scoped ones:
// those are defined where their scope is named, and until then may be
// explicitly specialized ([temp.expl.spec]/1.7).
template <typename T> struct D {
    enum class E { e1 };
};
template <> enum class D<int>::E;
D<int>::E d1 = D<int>::E::e1; // expected-error {{incomplete type 'D<int>::E' named in nested name specifier}}
template <> enum class D<int>::E { e2 };
D<int>::E d2 = D<int>::E::e2;
D<long> unused;
template <> enum class D<long>::E { e4 };
D<long>::E d4 = D<long>::E::e4;

// an enumerator-list ill-formed for these arguments is an error only where
// the enumeration's scope is named
template <typename T> struct Lazy {
    enum class E {
        e = T::error // expected-error {{type 'double' cannot be used prior to '::' because it has no members}}
    };
};
Lazy<double> fine;
Lazy<double>::E also_fine;
Lazy<double>::E named = decltype(named)::e; // expected-note {{in instantiation of enumeration 'Lazy<double>::E' requested here}}

// named from within the class
template <typename T> struct Inside {
    enum class E : T { a = 4 };
    int arr[(int)E::a];
};
static_assert(sizeof(Inside<int>) == 4 * sizeof(int), "");

// named first, then specialized: too late
D<char>::E d3 = D<char>::E::e1; // expected-note {{first required here}}
template <> enum class D<char>::E { e3 }; // expected-error {{explicit specialization of 'E' after instantiation}}
