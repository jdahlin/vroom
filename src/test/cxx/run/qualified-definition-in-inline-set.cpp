/* [namespace.def]/7: a qualified definition where the namespace and an inline one of its set both
   declare the name: the namespace's own function. */
namespace lib
{
inline namespace v1 { struct stream { int value = 0; }; stream &operator<<(stream &, const char *); }
stream &operator<<(stream &, const wchar_t *);
}
lib::stream &lib::operator<<(stream &to, const wchar_t *) { to.value += 2; return to; }
int main()
{
    lib::stream s;
    s << L"a";
    return s.value - 2;
}
