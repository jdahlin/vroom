// [expr.delete]/6, [class.dtor]/13: a destroying operator delete in a class
// with a virtual destructor; delete through the base calls it via the
// deleting destructor, once, and the destructor runs inside it (protobuf's
// MessageLite)
namespace std
{
struct destroying_delete_t {
    explicit destroying_delete_t() = default;
};
inline constexpr destroying_delete_t destroying_delete{};
} // namespace std

extern "C" void free(void *);

int destroyed = 0;
int deleted = 0;

struct Base {
    virtual ~Base()
    {
        destroyed++;
    }
    void operator delete(Base *p, std::destroying_delete_t)
    {
        deleted++;
        p->~Base();
        free(p);
    }
};

struct Derived : Base {
    int x = 3;
    ~Derived() override
    {
        destroyed += 10;
    }
};

struct Leaf : Derived {
    ~Leaf() override
    {
        destroyed += 100;
    }
};

int main()
{
    Base *b = new Derived;
    delete b;
    if (deleted != 1 || destroyed != 11)
        return 1;
    destroyed = deleted = 0;
    Base *l = new Leaf;
    delete l;
    if (deleted != 1 || destroyed != 111)
        return 2;
    return 0;
}
