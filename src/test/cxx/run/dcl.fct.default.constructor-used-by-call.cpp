// cxx-run-flags: -std=c++23
// [dcl.fct.default]/9, [temp.inst]/5: a default argument uses the constructor
// that converts it where a call uses it, not where it is written: a class
// template's constructor whose definition needs a class that stays incomplete
// is not instantiated (LibreOffice's weld::Builder, a rtl::Reference)
extern "C" int printf(const char *, ...);

template <class T> struct Reference {
    T *body;
    Reference(T *b) : body(b)
    {
        printf("Reference\n");
        if (body)
            body->acquire();
    }
    ~Reference()
    {
        if (body)
            body->release();
    }
};
class Incomplete;
struct Builder {
    virtual int weld(int n, const Reference<Incomplete> &r = nullptr) = 0;
    int unused(Reference<Incomplete> r = nullptr);
};

struct Counted {
    int count = 0;
    void acquire() { printf("acquire %d\n", ++count); }
    void release() { printf("release %d\n", count--); }
} counted;
int by_reference(const Reference<Counted> &r = &counted)
{
    return r.body->count;
}
template <class T> int by_value(Reference<T> r = &counted)
{
    return r.body->count + 10;
}

int main()
{
    printf("%d\n", by_reference());
    printf("%d\n", by_value<Counted>());
}
