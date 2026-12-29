//% flags -fexceptions -frtti
//% skip when=os:windows why=the null pointer is __RTtypeid's there, not __cxa_bad_typeid's
/* [expr.typeid]/2: a null pointer dereferenced throws std::bad_typeid, also
   where the glvalue is the right operand of a comma or an operand of a
   conditional ([impl.clang]). */
namespace std
{
class type_info
{
  public:
    const void *table;
    const char *name;
};
} // namespace std
/* (in place of the library's, which throws a std::bad_typeid) */
extern "C" [[noreturn]] void __cxa_bad_typeid()
{
    throw 1;
}

struct Base {
    virtual ~Base()
    {
    }
};
struct Derived : Base {
};

static bool throws_behind_comma(Base *p, int &evaluated)
{
    try {
        (void)typeid((evaluated++, *p)).name;
    } catch (int) {
        return true;
    }
    return false;
}

static bool throws_in_conditional(bool first, Base *p, Base &other)
{
    try {
        (void)typeid(first ? *p : other).name;
    } catch (int) {
        return true;
    }
    return false;
}

int main()
{
    int evaluated = 0;
    Derived object;
    if (!throws_behind_comma(nullptr, evaluated) || evaluated != 1)
        return 1;
    if (throws_behind_comma(&object, evaluated) || evaluated != 2)
        return 2;
    if (!throws_in_conditional(true, nullptr, object) ||
        throws_in_conditional(false, nullptr, object) ||
        throws_in_conditional(true, &object, object))
        return 3;
    Base *p = &object;
    if (&typeid((evaluated++, *p)) != &typeid(Derived))
        return 4;
    return 0;
}
