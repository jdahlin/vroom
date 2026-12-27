//% flags -fms-extensions
// [ext:microsoft_uuidof] on Linux: of a dependent operand a vendor extended
// expression in a name ([impl.clang]); the object of a GUID is named by it
struct _GUID {
    unsigned Data1;
    unsigned short Data2, Data3;
    unsigned char Data4[8];
};
struct __declspec(uuid("20000000-0000-0000-C000-000000000046")) I {
};
template <class T> decltype(__uuidof(T).Data1) of_type(T)
{
    return __uuidof(T).Data1;
}
template <class T> decltype(__uuidof(T{}).Data1) of_object(T)
{
    return __uuidof(T{}).Data1;
}
template <const _GUID *Id> struct Named {
    static const _GUID *id()
    {
        return Id;
    }
};
void pass(Named<&__uuidof(I)>)
{
}

int main()
{
    pass({});
    if (of_type(I()) != 0x20000000 || of_object(I()) != 0x20000000)
        return 1;
    return Named<&__uuidof(I)>::id()->Data4[0] != 0xc0;
}
