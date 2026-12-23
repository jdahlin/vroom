/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.base.init]/6, /12: a delegating constructor makes no subobject, so
   their destructors are not defined for it */
static int released;

template <class T> struct Owned {
    T *held;
    Owned() : held(nullptr)
    {
    }
    ~Owned()
    {
        if (held)
            held->release();
    }
};

struct Data;

struct Path {
    explicit Path(int n);
    Path() : Path(1)
    {
    }
    ~Path();
    int kind;
    Owned<Data> data;
};

struct Data {
    void release()
    {
        released++;
    }
};

static Data shared;

Path::Path(int n) : kind(n)
{
    data.held = &shared;
}

Path::~Path()
{
}

int main()
{
    {
        Path a;
        Path b(2);
        if (a.kind + b.kind != 3)
            return 1;
    }
    return released - 2;
}
