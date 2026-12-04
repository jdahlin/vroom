// [class.dtor]/12: a virtual destructor that is deleted is never defined,
// so its class's deleted operator delete is not looked up for it (clang's
// ThreadSafetyTIL.h: SExpr's operator delete and Future's ~Future()).
struct SExpr {
    void *operator new(decltype(sizeof 0), void *p) { return p; }
    void operator delete(void *) = delete;
    virtual int value() const { return 1; }
};
struct Future : SExpr {
    int v = 41;
    int value() const override { return v + 1; }
    virtual ~Future() = delete;
};
alignas(Future) static unsigned char storage[sizeof(Future)];
int main()
{
    SExpr *e = new (static_cast<void *>(storage)) Future;
    return e->value() == 42 ? 0 : 1;
}
