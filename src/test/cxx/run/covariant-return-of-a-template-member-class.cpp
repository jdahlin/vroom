/* cxx-run-flags: -std=c++20 */
/* [class.virtual]/8: a covariant return type that is a member class of a class template, which is instantiated to know its
   base class */
struct Base {
    struct Internal {
        virtual ~Internal() {}
        virtual int id() const { return 1; }
    };
    virtual Internal *in() = 0;
};
template <class T> struct Member : Base {
    void set(const T &t) { update(t); }

  private:
    struct Internal : Base::Internal {
        T t;
        int id() const override;
    };
    Internal *in() override { return &internal; }
    void update(const T &);
    Internal internal;
};
template <> void Member<bool>::update(const bool &b)
{
    internal.t = b;
}
template <> int Member<bool>::Internal::id() const
{
    return 2 + t;
}
int main()
{
    Member<bool> m;
    m.set(true);
    Base &b = m;
    return b.in()->id() != 3;
}
