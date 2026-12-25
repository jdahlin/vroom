/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// [impl.clang] The destructor of a class that is final, or that is final itself, is called directly by a destructor call
// and by a delete-expression, at every level: each works where the object's virtual table pointer is a base class's.
extern "C" int printf(const char *, ...);
extern "C" void free(void *);
extern "C" void *malloc(__SIZE_TYPE__);

struct Base {
    const char *name = "base";
    virtual ~Base()
    {
        printf("~Base\n");
    }
};

template <class T> struct Member {
    T value = 3;
    ~Member()
    {
        printf("~Member %d\n", static_cast<int>(value));
    }
};

struct FinalClass final : Base {
    Member<int> member;
    void operator delete(void *p, __SIZE_TYPE__ size)
    {
        printf("delete %d\n", static_cast<int>(size));
        free(p);
    }
};

template <class T> struct FinalDestructor : Base {
    Member<T> member;
    ~FinalDestructor() final
    {
        printf("~FinalDestructor\n");
    }
};

struct Open : Base {
    Member<short> member;
};
struct Derived : Open {
    ~Derived()
    {
        printf("~Derived\n");
    }
};

void *operator new(__SIZE_TYPE__, void *at) noexcept
{
    return at;
}
void *operator new(__SIZE_TYPE__ size)
{
    return malloc(size);
}
void operator delete(void *p) noexcept
{
    printf("::delete\n");
    free(p);
}
void operator delete(void *p, __SIZE_TYPE__) noexcept
{
    printf("::delete\n");
    free(p);
}

// the object as a base class's destructor leaves it
template <class T> T *with_table_of_base(T *object)
{
    alignas(Base) char bytes[sizeof(Base)];
    Base *base = new (bytes) Base;
    __builtin_memcpy(static_cast<void *>(object), bytes, sizeof(void *));
    __asm__ volatile("" : : "r"(base), "r"(object) : "memory");
    return object;
}

int main()
{
    delete with_table_of_base(new FinalClass);
    delete with_table_of_base(new FinalDestructor<long>);
    ::delete with_table_of_base(new FinalClass);
    alignas(FinalClass) char bytes[sizeof(FinalClass)];
    with_table_of_base(new (static_cast<void *>(bytes)) FinalClass)->~FinalClass();
    // this one by the table
    Open *open = new Derived;
    delete open;
    return 0;
}
