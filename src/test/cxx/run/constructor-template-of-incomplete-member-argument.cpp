//% flags -std=c++20
/* [temp.inst]/5, [class.base.init]/12: the definition of a constructor
   template destroys no subobject until it is instantiated, so a member's
   destructor that needs a class still incomplete is not instantiated for it
   (Skia's GrBackendFormat) */
template <class Base, unsigned long Size> class Any {
public:
    Any() = default;
    ~Any()
    {
        if (valid)
            get()->~Base();
    }
    template <class T> void emplace(const T &x)
    {
        new (data) T(x);
        valid = true;
    }
    Base *get() { return reinterpret_cast<Base *>(data); }

private:
    alignas(8) char data[Size];
    bool valid = false;
};

void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }

class Data;
class Format {
public:
    Format();
    ~Format();

private:
    friend Format make(int &);
    template <class T> Format(int k, const T &x) : kind(k) { any.emplace(x); }
    int kind;
    Any<Data, 32> any;
};

struct Holder {
    Format f;
};
Format make(int &destroyed);
int use(int &destroyed)
{
    Format f = make(destroyed);
    return 0;
}

class Data {
public:
    virtual ~Data() {}
};
struct Counted : Data {
    explicit Counted(int &n) : count(n) {}
    ~Counted() override { count++; }
    int &count;
};
Format::Format() : kind(0) {}
Format::~Format() {}
Format make(int &destroyed) { return Format(1, Counted(destroyed)); }

int main()
{
    int destroyed = 0;
    use(destroyed);
    Holder h;
    return destroyed != 2;
}
