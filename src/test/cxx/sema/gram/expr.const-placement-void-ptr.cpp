// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -verify-ignore-unexpected=note %s
void *operator new(decltype(sizeof(0)), void *) noexcept;
namespace std {
constexpr bool bad() { // expected-error {{never produces a constant expression}}
    int x = 1;
    void *vp = &x;
    ::new (vp) float(1.0f);
    return true;
}
}
static_assert(std::bad()); // expected-error {{not an integral constant expression}}
