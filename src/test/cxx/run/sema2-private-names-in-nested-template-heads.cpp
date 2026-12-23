/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem]/1, [class.access]/6: both template-heads of a member template
   defined outside its class belong to one declaration, a member's */
struct Stats {
 private:
  enum Cat { kA, kB };
 private:
  template <Cat c> class Scope { public: static int Cat(); template <class... A> void start(A...); int go() { start(1); return Cat(); } };
 public:
  static int run() { Scope<kB> s; return s.go(); }
};
template <Stats::Cat c> int Stats::Scope<c>::Cat() { return c; }
template <Stats::Cat c> template <class... A> void Stats::Scope<c>::start(A...) {}
int main() { return Stats::run() - 1; }
