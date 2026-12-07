// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify -verify-ignore-unexpected=note %s
void *operator new(decltype(sizeof(0)), void *) noexcept;
namespace std {
constexpr bool bad() { // expected-error {{never produces a constant expression}}
    int *p = new int(1);
    delete p;
    ::new (p) int(2);
    return true;
}
}
static_assert(std::bad()); // expected-error {{not an integral constant expression}}
