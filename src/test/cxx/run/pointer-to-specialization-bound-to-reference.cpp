/* cxx-run-flags: -std=c++20 */
/* [temp.inst]/2, [over.ics.ref]/2: whether D<T> * converts to the const V * a reference is bound to depends on D<T>'s bases,
   which are instantiated to know */
struct Value {
    virtual ~Value() {}
    virtual int kind() const { return 1; }
};
struct Failure {
};
template <class S> struct Result {
    S held{};
    int how = 0;
    Result(const S &s) : held(s), how(1) {}
    Result(S &&s) : held(s), how(2) {}
    Result(const Failure &) {}
    Result(Failure &&) {}
};
template <class C, class B> struct Castable : B {
    using B::B;
};
template <class T> struct Scalar : Castable<Scalar<T>, Value> {
    T t;
    int kind() const override { return 2 + sizeof(T); }
};
template <class T> struct Never;
template <class T> struct Never : Value {
};
template <class T> T *get()
{
    static T t;
    return &t;
}
template <class T> Result<const Value *> made()
{
    return get<Scalar<T>>();
}
static int taken(const Value *const &v) { return v->kind(); }
static int taken(const Failure *const &) { return 0; }
int main()
{
    Never<char> *null = nullptr;
    const Value *&&bound = null;
    Result<const Value *> r = made<int>();
    return r.how != 2 || r.held->kind() != 6 || taken(get<Scalar<char>>()) != 3 || bound;
}
