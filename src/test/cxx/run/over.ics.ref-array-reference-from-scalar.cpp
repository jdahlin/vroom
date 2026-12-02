/* [over.ics.ref], [dcl.init.ref]/5.4.2, [conv]: a const reference to an
   array from a scalar has no implicit conversion sequence: that candidate
   is not viable, the others decide (V8's add_crash_key overload set with
   const TraceRingBuffer &, char[513], in heap.cc) */
using Buf = char[8];
int f(const Buf &) { return 1; }
int f(const unsigned long &) { return 2; }
int g(const int (&)[2]) { return 1; }
int g(double) { return 2; }
int main() {
  unsigned long v = 3;
  if (f(v) != 2) return 1;
  if (g(4) != 2) return 2;
  return 0;
}
