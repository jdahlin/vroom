// [ext:microsoft_uuidof] __uuidof: the GUID __declspec(uuid("...")) gives a
// class, through a pointer, reference or array, or by its template arguments;
// one object for each GUID, a constant and a template argument too, in a
// template the instantiation's.  [impl.msvc]: decltype of it is const _GUID.
typedef struct _GUID {
    unsigned long Data1;
    unsigned short Data2, Data3;
    unsigned char Data4[8];
} GUID;

struct __declspec(uuid("00000000-0000-0000-C000-000000000046")) __declspec(
    novtable) IUnknown {
    virtual long QueryInterface(const GUID &id, void **out) = 0;
    template <class Q> long QueryInterface(Q **out)
    {
        return QueryInterface(__uuidof(Q), reinterpret_cast<void **>(out));
    }
};
class __declspec(uuid("{12345678-9abc-DEF0-1234-56789abcdef0}")) Later;
class Later
{
};
struct __declspec(uuid("20000000-0000-0000-C000-000000000046")) Named *named;
enum __declspec(uuid("30000000-0000-0000-C000-000000000046")) Kind { First };
struct None {
};
template <class T, class U = int> struct Holder {
};
template <class... T> struct Pack {
};
template <class T> struct Outer {
    struct __declspec(uuid("40000000-0000-0000-C000-000000000046")) Inner {
    };
};

static_assert(sizeof(__uuidof(Later)) == 16);
static_assert(__uuidof(Later).Data1 == 0x12345678);
static_assert(__uuidof(Later).Data2 == 0x9abc);
static_assert(__uuidof(Later).Data3 == 0xdef0);
static_assert(__uuidof(Later).Data4[0] == 0x12);
static_assert(__uuidof(Later).Data4[7] == 0xf0);
static_assert(__uuidof(Kind).Data1 == 0x30000000);
static_assert(__uuidof(Outer<int>::Inner).Data1 == 0x40000000);
static_assert(&__uuidof(IUnknown) == &__uuidof(const IUnknown *));
static_assert(&__uuidof(IUnknown) == &__uuidof(IUnknown &));
static_assert(&__uuidof(Later) == &__uuidof(Later[2][3]));
static_assert(&__uuidof(IUnknown) == &__uuidof(Holder<IUnknown>));
static_assert(&__uuidof(IUnknown) == &__uuidof(Holder<Holder<IUnknown *>>));
static_assert(&__uuidof(IUnknown) == &__uuidof(Holder<None, IUnknown>));
static_assert(&__uuidof(IUnknown) == &__uuidof(Pack<None, IUnknown>));
static_assert(&__uuidof(IUnknown) != &__uuidof(Later));
static_assert(noexcept(__uuidof(IUnknown)));

template <class T, class U> struct Same {
    static constexpr bool value = false;
};
template <class T> struct Same<T, T> {
    static constexpr bool value = true;
};
static_assert(Same<decltype(__uuidof(Later)), const _GUID>::value);
static_assert(Same<decltype((__uuidof(Later))), const _GUID &>::value);

template <const GUID *Id> struct ByPointer {
    static constexpr unsigned long first = Id->Data1;
};
template <const GUID &Id> struct ByReference {
    static constexpr unsigned short second = Id.Data2;
};
template <class T, const GUID *Id = &__uuidof(T)> struct Pointer {
    static const GUID &id()
    {
        return *Id;
    }
};
static_assert(ByPointer<&__uuidof(Named)>::first == 0x20000000);
static_assert(ByReference<__uuidof(Later)>::second == 0x9abc);
static_assert(
    Same<Pointer<Later>, Pointer<Later, &__uuidof(Later *)>>::value);

template <class T> const GUID &of()
{
    return __uuidof(T);
}
template <class T> const GUID &of_object(T **object)
{
    return __uuidof(**object);
}
template <class T>
auto has_guid(T *) -> decltype(__uuidof(T).Data1, true)
{
    return true;
}
template <class T> bool has_guid(...)
{
    return false;
}

/* the operand decides whether sizeof and noexcept of it are valid */
template <class T> char measured(char (*)[sizeof(__uuidof(T))]);
template <class T> long measured(...);
template <class T> char throwing(char (*)[noexcept(__uuidof(T)) + 1]);
template <class T> long throwing(...);
static_assert(sizeof(measured<Later>(nullptr)) == 1);
static_assert(sizeof(measured<None>(nullptr)) == sizeof(long));
static_assert(sizeof(throwing<Later>(nullptr)) == 1);
static_assert(sizeof(throwing<None>(nullptr)) == sizeof(long));

struct Object : IUnknown {
    long QueryInterface(const GUID &id, void **out) override
    {
        *out = nullptr;
        if (&id == &__uuidof(Later))
            return 1;
        if (id.Data1 == 0x20000000)
            return 2;
        return 0;
    }
};

const GUID *from_data = &__uuidof(Later);
constexpr GUID copied = __uuidof(Later);

#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

int main()
{
    check(from_data == &__uuidof(Later) && from_data == &of<Later>());
    check(copied.Data4[1] == 0x34 && from_data->Data4[6] == 0xde);
    Later *later = nullptr;
    check(&of_object(&later) == from_data);
    check(&Pointer<Later>::id() == from_data);
    /* the GUID of zeros */
    const GUID &zero = __uuidof(0);
    check(&zero == &__uuidof(1 - 1) && &zero == &__uuidof(nullptr) && !zero.Data1 && !zero.Data4[7]);
    check(has_guid<Later>(nullptr) && !has_guid<None>(nullptr));
    /* the operand is not evaluated */
    int evaluated = 0;
    check(&__uuidof(*(evaluated++, later)) == from_data && !evaluated);
    Object object;
    IUnknown *base = &object;
    check(base->QueryInterface(&later) == 1);
    check(base->QueryInterface(&named) == 2);
    return 0;
}
