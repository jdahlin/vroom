/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.unqual]/10: a name in a friend declaration naming a member
// function that is not found in the member's class is looked up as in the class
// granting friendship: its members, its bases', its namespace's
namespace client
{
class Operation;
struct Base {
    struct Inherited {
    };
};
} // namespace client
class Data {
    friend class client::Operation;

  public:
    explicit Data(client::Operation &);
    int take(client::Operation &, client::Base::Inherited) const;
    int value;
};
namespace client
{
struct Local {
};
class Operation : public Base {
    friend Data::Data(Operation &);
    friend int Data::take(Operation &, Inherited) const;
    int secret = 5;
};
template <class T> class Holder {
    friend Data::Data(Operation &);
    T held = 1;

  public:
    T get() const { return held; }
};
} // namespace client
Data::Data(client::Operation &o) : value(o.secret) {}
int Data::take(client::Operation &o, client::Base::Inherited) const
{
    return o.secret + value;
}

int main()
{
    client::Operation o;
    Data d(o);
    client::Holder<int> h;
    return d.value != 5 || d.take(o, {}) != 10 || h.get() != 1;
}
