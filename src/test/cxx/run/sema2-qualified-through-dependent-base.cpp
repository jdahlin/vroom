/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/6: in a class template, a member named with a base of a
   dependent base qualifying it is found by each specialization */
struct Vehicle { int n = 5; static int s() { return 3; } virtual int Crash(bool f) { return 1; } typedef int I; enum { K = 2 }; };
template <class T, int Type> struct Spec : Vehicle { int m = 2; };
template <class T> struct Ground : Spec<T, 1> {
    int Crash(bool f) override { return Vehicle::Crash(f) + 1; }
    int data(Ground &o, Ground *p) { return this->Vehicle::n + o.Vehicle::n + p->Vehicle::n + this->Vehicle::s() + Vehicle::s() + this->Vehicle::K; }
    int via(Ground *p) { return p->Spec<T, 1>::m; }
};
struct Train : Ground<Train> { int Crash(bool f) override { return 100; } };
int main() {
    Train t;
    Ground<int> g;
    return (g.Crash(true) - 2) + (t.data(t, &t) - 23) + (t.via(&t) - 2);
}
