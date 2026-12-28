// cxx-run-flags: -std=c++23 -fno-rtti
// [basic.def.odr]/7: a virtual function that is not pure is odr-used: a class
// template's that a virtual table here has by way of a class another unit
// constructs is instantiated here (LibreOffice's cppu::WeakImplHelper under
// ucbhelper::InteractionRequest).  That unit is missing: Request's constructor
// and destructor are weak and not called; the program links.
extern "C" int printf(const char *, ...);

struct Interface {
    virtual void acquire() = 0;
    virtual int count() = 0;
};
struct Provider {
    virtual void acquire() = 0;
};
struct Weak {
    int held = 0;
    virtual void acquire() { held++; }
    virtual void overridden() {}
};
template <class... Interfaces>
struct Helper : Weak, Provider, Interfaces... {
    void acquire() override { Weak::acquire(); }
    int count() override { return held; }
    void overridden() override { static_assert(sizeof...(Interfaces) == 9); }
};
struct Request : Helper<Interface> {
    __attribute__((weak)) Request();
    __attribute__((weak)) virtual ~Request();
    void overridden() override;
};
struct Document : Request {
    Document() {}
    void overridden() override {}
};

int main(int argc, char **)
{
    if (argc > 100) {
        Document document;
        Interface &used = document;
        used.acquire();
        return used.count();
    }
    printf("linked\n");
}
