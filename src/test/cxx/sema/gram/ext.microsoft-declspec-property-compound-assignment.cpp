// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] a compound assignment to a property, and its
// increment or decrement, call get= and then put=; C::p in a member
// function of a class derived from C is this->C::p.
struct P {
  __declspec(property(get = get, put = put)) int value;
  __declspec(property(get = get)) int read_only;
  int get();
  void put(int);
  void use() { value += 2; value <<= 1; ++value; --value; value++; value--; }
  void none() { read_only += 1; } // expected-error {{no setter defined for property 'read_only'}}
};
struct D : P {
  void use() { P::value *= 3; ++P::value; }
};
void outside(P &p, P *q) { p.value -= 1; q->value++; --p.value; }
