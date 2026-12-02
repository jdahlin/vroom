/* [class.mi]/4, [conv.ptr]: an xvalue of a class converted to its virtual
   base (an rvalue reference to the base binding std::move(derived)), the
   object changed through it (libc++'s operator<<(basic_ostream&&, ...) on a
   stream whose basic_ios is a virtual base, V8's d8.cc) */
struct Ios { int state = 0; virtual ~Ios() {} };
struct Ostream : virtual Ios { int written = 0; };
struct Ofstream : Ostream { int extra = 5; };
template <class T> T &&mv(T &t) { return static_cast<T &&>(t); }
int mark(Ios &&s) { s.state = 9; return s.state; }
Ostream &&put(Ostream &&o, int v) { o.written += v; return static_cast<Ostream &&>(o); }
int main() {
  Ofstream f;
  if (mark(mv(f)) != 9 || f.state != 9) return 1;
  put(mv(f), 3);
  put(put(mv(f), 1), 2);
  if (f.written != 6) return 2;
  return 0;
}
