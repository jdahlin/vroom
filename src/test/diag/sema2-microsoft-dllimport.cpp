/* diag-vxx-flags: --target=x86_64-pc-windows-msvc -std=c++20 */
/* [ext:microsoft_declspec] dllimport of what this unit defines or keeps to itself */
__declspec(dllimport) int defined = 1;
__declspec(dllimport) static int internal;
__declspec(dllimport) thread_local int each;
__declspec(dllimport) void body()
{
}
__declspec(dllimport) static void internal_function();
typedef __declspec(dllimport) int Type;
extern __declspec(dllimport) int later;
int later;
__declspec(dllimport) void later_function();
void later_function()
{
}
extern __declspec(dllimport) int imported;
constexpr int *address = &imported;
template <class T> __declspec(dllimport) void generic(T)
{
}
template <class T> __declspec(dllimport) int variable = 3;
template <class T> void redeclared(T);
template <class T> __declspec(dllimport) void redeclared(T);
struct Class {
    __declspec(dllimport) static int field;
};
int Class::field = 3;
void assembly()
{
    __asm__("# %0" : : "i"(&imported));
}
