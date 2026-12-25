/* cxx-run-flags: -std=c++20 */
// [temp.inst]/2: a member class with a data member of the specialization's type is
// defined where a name in it is looked up, while the specialization is.
struct Adapter { using T = int; };
template <class A> class Live : public A {
  public:
    class Calc {
      public:
        Calc(Live &l) : live(l) {}
        class Iterable {
          public:
            Iterable(Live &l) : live(l) {}
            int get() const { return live.hidden; }
          private:
            Live &live;
        };
        Iterable all() const { return Iterable(live); }
      private:
        Live &live;
    };
    class Big { public: Live *next; Live copy() { return *next; } };
    typename Calc::Iterable *seen = nullptr;
  private:
    int hidden = 7;
    friend class Calc;
    friend class Calc::Iterable;
};
struct User { Live<Adapter>::T x; Live<Adapter> l; };
int main()
{
    User u{0, {}};
    Live<Adapter>::Calc c(u.l);
    Live<Adapter>::Big b;
    b.next = &u.l;
    (void)b.copy();
    return c.all().get() != 7;
}
