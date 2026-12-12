// [ext:gnu_va_arg] va_arg of a type the default argument promotions
// change is undefined (clang warns and traps); vcc reads the promoted
// type, as the caller passed it.  Only the read itself is checked here,
// on vcc's side: clang's trap makes the program fail.
/* cxx-run-flags: -w */
/* cxx-run-vflags: -DVCC_SIDE */
typedef __builtin_va_list va_list;
enum Small : char { Five = 5 };
static int sum(int n, ...) {
  va_list ap;
  __builtin_va_start(ap, n);
  int total = 0;
#ifdef VCC_SIDE
  total += __builtin_va_arg(ap, char);
  total += __builtin_va_arg(ap, short);
  total += (int)__builtin_va_arg(ap, float);
  total += __builtin_va_arg(ap, Small);
  total += __builtin_va_arg(ap, bool);
#else
  total += (char)__builtin_va_arg(ap, int);
  total += (short)__builtin_va_arg(ap, int);
  total += (int)(float)__builtin_va_arg(ap, double);
  total += (Small)__builtin_va_arg(ap, int);
  total += (bool)__builtin_va_arg(ap, int);
#endif
  __builtin_va_end(ap);
  return total;
}
int main() {
  char c = 3;
  short s = -700;
  float f = 2.5f;
  Small e = Five;
  bool b = true;
  return sum(5, c, s, f, e, b) == 3 - 700 + 2 + 5 + 1 ? 0 : 1;
}
