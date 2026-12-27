// [ext:microsoft_uuidof], [impl.msvc]: the object of a GUID is named by it, in a
// template argument with the predeclared type __s_GUID
typedef struct _GUID {
    unsigned long Data1;
    unsigned short Data2, Data3;
    unsigned char Data4[8];
} GUID;
struct __declspec(uuid("20000000-0000-0000-C000-000000000046")) I;
struct __declspec(uuid("12345678-9ABC-DEF0-1234-56789ABCDEF0")) J;
template <const GUID *, const GUID *, const GUID *> struct Three {};
template <const GUID &> struct One {};
void three(Three<&__uuidof(I), &__uuidof(J), &__uuidof(I)>) {}
// MANGLE: ?three@@YAXU?$Three@$1?_GUID_20000000_0000_0000_c000_000000000046@@3U__s_GUID@@B$1?_GUID_12345678_9abc_def0_1234_56789abcdef0@@3U2@B$1?1@3U2@B@@@Z
void one(One<__uuidof(I)>) {}
// MANGLE: ?one@@YAXU?$One@$1?_GUID_20000000_0000_0000_c000_000000000046@@3U__s_GUID@@B@@@Z
const GUID &object() { return __uuidof(J); }
// MANGLE: _GUID_12345678_9abc_def0_1234_56789abcdef0
