// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// GNU local register variables (GCC manual 6.48.5.2): a block-scope
// register variable's asm label names a register of the target.
long f(long a) {
  register long x0 asm("x0") = a;
  register long out asm("x9");
  register int w asm("w3") = 1;
  register long v asm("v1");
  __asm__("add %0, %1, #1" : "=r"(out) : "r"(x0));
  return out + w + v;
}
void g() {
  register long bad asm("rbx"); // expected-error {{unknown register name 'rbx' in asm}}
}
