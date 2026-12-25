/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.attr.noreturn]/1: the first declaration of a function says
   noreturn if any does */
void plain();
[[noreturn]] void plain() {}
struct S {
    void member();
    template <class T> void member_template(T) {}
};
[[noreturn]] void S::member() {}
template <class T> void function_template(T);
template <class T> [[noreturn]] void function_template(T);
template <class T> void defined_later(T);
template <class T> [[noreturn]] void defined_later(T) {}
[[noreturn]] void first();
[[noreturn]] void first() {}
template <class T> [[noreturn]] void first_template(T);
template <class T> [[noreturn]] void first_template(T) {}
struct R {
    [[noreturn]] void in_class();
    [[noreturn]] void defined_in_class() {}
    template <class T> [[noreturn]] void templated(T) {}
};
[[noreturn]] void R::in_class() {}
