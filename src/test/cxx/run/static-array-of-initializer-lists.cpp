/* [dcl.init.list]/6, [class.temporary]/6: an array of std::initializer_lists
   of static storage (OpenTTD's _engine_sort_listing): each list's backing array
   is an object of the variable's storage duration, _ZGR..._ and _ZGR...0_ in
   the order met; the builder refused a list below the initializer's own. */
namespace std {
template <class T> class initializer_list {
    const T *first;
    decltype(sizeof 0) count;
    constexpr initializer_list(const T *f, decltype(sizeof 0) n) : first(f), count(n) {}
public:
    constexpr initializer_list() : first(nullptr), count(0) {}
    constexpr const T *begin() const { return first; }
    constexpr const T *end() const { return first + count; }
    constexpr decltype(sizeof 0) size() const { return count; }
};
} // namespace std
typedef unsigned StringID;
enum : StringID { A = 3, B = 4, C = 5 };
const std::initializer_list<const StringID> sort_listing[] = {{
    A, B,
}, {
    C,
}};
int main()
{
    return sort_listing[0].size() == 2 && sort_listing[1].size() == 1 && *sort_listing[1].begin() == 5 ? 0 : 1;
}
