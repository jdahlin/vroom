/* [class.default.ctor]/2: whether an implicit member is deleted is decided in
   its class's context, not in that of the code that asks: D is M's friend,
   Arr<M> is not (ICU's std::variant<Matcher, Pattern> in MFDataModel). */
template <class T> struct Arr { T x[1]; };
class M {
    M() {}
    friend class D;

  public:
    M(const M &);
};
class D {
  public:
    D();
    bool g();
};

D::D() { static_assert(!__is_constructible(Arr<M>), ""); }
bool D::g() { return __is_constructible(Arr<M>); }

int main()
{
    D d;
    return d.g();
}
