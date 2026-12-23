/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.protected]/1: an object of the base class, also one cast to it, gives no access to its protected members */
struct Segment {
  protected:
    int entry;
    int &at(int);
};
struct External : Segment {};
struct Table : External {
    int through(External *o) { return o->External::at(1); }
    int data(External *o) { return o->Segment::entry; }
    int cast() { return static_cast<External &>(*this).at(1); }
    int in_lambda()
    {
        return [](External &x) { return x.Segment::at(1); }(*this);
    }
};
