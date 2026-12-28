/* diag-vxx-flags: -ferror-limit=0 -std=c++20 -Wno-dangling */
/* [impl.clang] (not [class.temporary]/6 as CWG1697 has it): the temporaries
   that the references of an object written T{...} are bound to are not
   extended to the constexpr or constinit variable that it initializes; those
   of a braced-init-list, and of an object a reference is bound to, are */
struct C { const int &r; };
struct D { C c; };
struct M { const int &r = 5; };
struct R { const C &c; };

constexpr C list = {1};
constexpr C direct{1};
constexpr D lists = {{1}};
constexpr C conditional = true ? C{1} : C{2};
constexpr const C &bound = C{1};
constexpr const D &bound_nested = D{C{1}};
constexpr R member_bound = {C{1}};
constexpr M default_member = {};
const C not_constexpr = C{1};

constexpr C written = C{1};
constexpr C parenthesized = (C{1});
constexpr C given(C{1});
constexpr C cast = static_cast<C>(C{1});
constexpr C comma = (0, C{1});
constexpr D element = {C{1}};
constexpr D whole = D{{1}};
constexpr C array[1] = {C{1}};
constexpr auto deduced = C{1};
constexpr M written_default_member = M{};
constexpr R written_bound = R{C{1}};
constinit C constant = C{1};
constexpr C written_conditional = C{true ? C{1} : C{2}};
constexpr C listed_conditional = {true ? C{1} : C{2}};
constexpr C copied_list({1});
constexpr C functional_list = C({1});
constexpr const C &bound_list = C({1});
void local() { static constexpr C l = C{1}; }

template <class T> struct Member {
    static constexpr T list{1};
    static constexpr T written = T{1};
    static constexpr C of_no_parameter = C{1};
};
constexpr int from_list = Member<C>::list.r;
const C *from_written = &Member<C>::written;
const C *from_refused = &Member<C>::of_no_parameter;
template <class T> void function()
{
    static constexpr T list{1};
    static constexpr T written = T{1};
}
template void function<C>();

/* /6.4: a member of reference type extends nothing */
constexpr const int &through_reference = C{1}.r;
constexpr const C &through_member = D{{1}}.c;
