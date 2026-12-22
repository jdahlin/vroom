/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.compare.default]/6: the members of an anonymous struct are compared as the class's own.  (clang 23
   accepts this and crashes making the code.) */
/* ([cmp.categories], the part used here) */
namespace std {
struct partial_ordering { signed char v; static const partial_ordering less, equivalent, greater, unordered; friend constexpr bool operator==(partial_ordering a, int){return a.v==0;} friend constexpr bool operator<(partial_ordering a,int){return a.v==-1;} friend constexpr bool operator>(partial_ordering a,int){return a.v==1;} friend constexpr bool operator<=(partial_ordering a,int){return a.v<=0;} friend constexpr bool operator>=(partial_ordering a,int){return a.v==0||a.v==1;} friend constexpr bool operator==(partial_ordering,partial_ordering)=default;};
inline constexpr partial_ordering partial_ordering::less{-1}, partial_ordering::equivalent{0}, partial_ordering::greater{1}, partial_ordering::unordered{2};
struct weak_ordering { signed char v; static const weak_ordering less, equivalent, greater; constexpr operator partial_ordering() const { return {v}; } friend constexpr bool operator==(weak_ordering a, int){return a.v==0;} friend constexpr bool operator<(weak_ordering a,int){return a.v<0;} friend constexpr bool operator>(weak_ordering a,int){return a.v>0;} friend constexpr bool operator<=(weak_ordering a,int){return a.v<=0;} friend constexpr bool operator>=(weak_ordering a,int){return a.v>=0;} };
inline constexpr weak_ordering weak_ordering::less{-1}, weak_ordering::equivalent{0}, weak_ordering::greater{1};
struct strong_ordering { signed char v; static const strong_ordering less, equal, equivalent, greater; constexpr operator partial_ordering() const { return {v}; } constexpr operator weak_ordering() const { return {v}; } friend constexpr bool operator==(strong_ordering a, int){return a.v==0;} friend constexpr bool operator<(strong_ordering a,int){return a.v<0;} friend constexpr bool operator>(strong_ordering a,int){return a.v>0;} friend constexpr bool operator<=(strong_ordering a,int){return a.v<=0;} friend constexpr bool operator>=(strong_ordering a,int){return a.v>=0;} };
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0}, strong_ordering::equivalent{0}, strong_ordering::greater{1};
}
struct Anonymous {
    struct {
        int x;
        int y;
    };
    int z;
    bool operator==(const Anonymous &) const = default;
    auto operator<=>(const Anonymous &) const = default;
};

int main()
{
    Anonymous p{{1, 2}, 3}, q{{1, 2}, 3};
    if (!(p == q && p <= q))
        return 1;
    q.y = 5;
    if (!(p != q && p < q))
        return 2;
    q.y = 2;
    q.z = 0;
    if (!(p != q && p > q))
        return 3;
    return 0;
}
