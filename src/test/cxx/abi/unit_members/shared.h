/* members of a class both units share that name a type each unit has of its
   own, and the type information of such a type ([impl.clang]: they are the
   unit's) */
#ifndef SHARED_H
#define SHARED_H

namespace std
{
class type_info;
}

namespace
{
struct OfUnit {
    int value = UNIT;
};
} // namespace
template <class T> struct Iterator {
    T of;
};
enum { First } unnamed;

/* a class both units share, whose members name a type each has of its own
   ([impl.clang]: such a member is the unit's) */
struct Members {
    static OfUnit object;
    static inline Iterator<OfUnit> inline_object{};
    Iterator<OfUnit> made() { return {}; }
    virtual int called(OfUnit *of) { return of->value; }
    int kept(OfUnit)
    {
        static int calls = UNIT;
        return ++calls;
    }
    int outside(OfUnit *of);
    auto closure(OfUnit) { return [] { return UNIT; }; }
};
OfUnit Members::object;
int Members::outside(OfUnit *of) { return of->value + 1; }
static int members_of_unit()
{
    OfUnit of;
    Members m;
    return Members::object.value + Members::inline_object.of.value +
           m.made().of.value + m.called(&of) + m.kept(of) + m.outside(&of) +
           m.closure(of)();
}

inline const void *address_of(const std::type_info &type) { return &type; }

int members_in_callee();
const void *type_in_callee();

#endif
