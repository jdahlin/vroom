//% flags -fno-rtti -fexceptions
/* cxx-run-requires: os!=windows */
/* [impl.clang] without RTTI, a unit that throws or catches a class whose virtual
   table is another unit's defines the type_info itself: the other unit, which
   may be compiled without it too, has none (Boost.ProgramOptions'
   options_description_no_rtti_test) */
struct Base {
    int value = 3;
    virtual void key();
};

struct Derived : Base {
    virtual void other_key();
};

int main()
{
    try {
        throw 4;
    } catch (Derived &) {
        return 1;
    } catch (Base &) {
        return 2;
    } catch (int caught) {
        return caught != 4;
    }
    return 3;
}
