/* [basic.lval]/7, [conv.rval], [class.mi]/4: a class prvalue converted to
   its virtual base is materialized first: the temporary is changed through
   the base and destroyed at the end of the full-expression (a temporary
   std::ofstream's basic_ios in V8's d8.cc) */
int destroyed = 0;
struct Ios { int state = 0; virtual ~Ios() { destroyed++; } };
struct Ostream : virtual Ios { int written = 0; };
struct Ofstream : Ostream { int extra = 5; explicit Ofstream(int w) { written = w; } };
int mark(Ios &&s) { s.state = 9; return s.state + 1; }
int peek(const Ostream &o) { return o.written; }
int main() {
  if (mark(Ofstream(1)) != 10) return 1;
  if (destroyed != 1) return 2;
  if (peek(Ofstream(4)) != 4) return 3;
  if (destroyed != 2) return 4;
  return 0;
}
