/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.mfct]/1 member functions declared in their class and
   defined out of it, in the namespace that encloses the class: not inline
   (an external definition), their bodies in the class's scope ([basic.scope.class]),
   const ones ([class.this]) included */
struct Counter {
    int n;
    int get() const;
    void add(int by);
    int twice() const;
};
int Counter::get() const { return n; }
void Counter::add(int by) { n = n + by; }
int Counter::twice() const { return get() + this->get(); }
namespace ns {
struct P {
    int v;
    int value();
};
int P::value() { return v * 3; }
}
int ns_value() { ns::P p; p.v = 2; return p.value(); }
int main()
{
    Counter c;
    c.n = 1;
    c.add(4);
    return (c.get() - 5) + (c.twice() - 10) * 4 + (ns_value() - 6) * 16;
}
