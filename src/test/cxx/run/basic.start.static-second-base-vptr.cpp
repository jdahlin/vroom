/* [class.cdtor]/4, [abi:vtable-general]: a constant-initialized object's
   virtual table pointers: a second polymorphic base's points to its own part
   of the most derived class's virtual table */
struct A {
    virtual int a()
    {
        return 1;
    }
    int x = 3;
};
struct B {
    virtual int b()
    {
        return 2;
    }
    long long y = 4;
};
struct C : A, B {
    int a() override
    {
        return 11;
    }
    int b() override
    {
        return 12 + static_cast<int>(y);
    }
};
struct Holder {
    int n = 5;
    C inner[2];
};
C object;
Holder holder;

template <class T> __attribute__((noinline)) T *opaque(T *p)
{
    asm volatile("" : "+r"(p));
    return p;
}

int main()
{
    int wrong = 0;
    wrong += (opaque<A>(&object)->a() != 11) * 1;
    wrong += (opaque<B>(&object)->b() != 16) * 2;
    wrong += (opaque<B>(&holder.inner[1])->b() != 16) * 4;
    return wrong;
}
