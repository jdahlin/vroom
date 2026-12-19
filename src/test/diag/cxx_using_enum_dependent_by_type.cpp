//% flags -std=c++20
/* [enum.udecl]/1, [temp.dep.type]/9, /10: dependence is that of the type the
   name denotes, not of what it is spelled: a typedef member of the template
   that names a parameter, a member enumeration or class of the template (or an
   injected-class-name), a local enumeration of a function template, an alias
   template's specialization that still names the parameter, a template
   template-parameter's or a class template's specialization of a dependent
   argument; each is an error of the definition, every one of a template is
   reported */
/* diag-differs: clang words them "using-enum cannot name a dependent type" */
enum class E { a };
template <class T> using Same = T;
template <class T> using Twice = Same<T>;
template <class T> struct W { using type = T; };
template <int N> struct S { enum class F { b }; };
template <class T> struct Members {
    using U = T;
    using enum U;
    enum class F { c };
    using enum F;
    struct Nested { enum class G { d }; };
    using enum Nested::G;
    using enum Members;
};
template <class T> void local() {
    using V = T;
    using enum V;
    enum class L { e };
    using enum L;
}
template <class T> struct Aliases {
    using enum Twice<T>;
};
template <template <class> class C> void template_template() { using enum C<int>::F; }
template <int N> void value() { using enum S<N>::F; }
