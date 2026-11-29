namespace std {
class type_info {
  public:
    virtual ~type_info();
    bool operator==(const type_info &o) const { return this == &o; }
};
} // namespace std

template <class C> struct Base {
    int m = 1;
    virtual int f();
};
template <class C> int Base<C>::f() { return m; }
template <class C> struct Middle : virtual Base<C> {
    int n = 2;
    virtual int g() { return n; }
};
template <class C> struct Out : virtual Middle<C> {
    virtual int h() { return 3; }
};
/* (no key function: only an inline virtual function) */
template <class C> struct NoKey {
    virtual int p() { return 4; }
};
template <class C> struct Pure {
    virtual int p() = 0;
    virtual int q() { return 5; }
};
/* (not dynamic: its type_info is each unit's that needs it) */
template <class C> struct Plain {};
