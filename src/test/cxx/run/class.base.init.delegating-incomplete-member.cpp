/* [class.base.init]/12: only a non-delegating constructor potentially
   invokes its subobjects' destructors; [except.ctor]/4: a delegating one
   invokes the class's own.  A member smart pointer to a class declared
   only, completed later (Skia's sk_sp<SkPathData> in SkPath): the inline
   delegating constructor does not instantiate the pointer's destructor. */
int unrefs = 0;
template <class T> struct ref_ptr {
    T *p = nullptr;
    ref_ptr() = default;
    ~ref_ptr()
    {
        if (p)
            p->unref();
    }
};
class Data;
class Path {
public:
    explicit Path(int fill);
    Path() : Path(0) {}
    ~Path();
    int fill;
    ref_ptr<Data> data;
};
class Data {
public:
    void unref() { unrefs++; }
};
Path::Path(int f) : fill(f) { data.p = new Data; }
Path::~Path() {}
int main()
{
    {
        Path p;
        if (p.fill != 0)
            return 1;
    }
    if (unrefs != 1)
        return 2;
    return 0;
}
