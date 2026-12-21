/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.derived] non-virtual base classes: the Itanium layout of
   bases (an empty one at offset zero, a POD's whole size, another's data
   size: its tail padding reused), members of bases found by
   [class.member.lookup] through E1.E2, unqualified names in members and
   X::m, a base's data members read and written through the derived
   object, a base's member functions called for it (this adjusted to the
   base class subobject), multiple bases at their offsets */
struct Empty {};
struct Point {
    int x, y;
    int sum() const { return x + y; }
    static int origin() { return 0; }
};
struct Named {
    char tag;
    int code() const { return tag * 2; }
};
struct Labelled : Point, Named {
    int weight;
    int total() const { return sum() + code() + weight; }
    void scale(int by) { x = x * by; y = y * by; weight = weight * by; }
};
struct Tagged : Empty, Point {};
class Hidden {
    int secret;
    char c;
  public:
    void set(int v) { secret = v; c = 1; }
    int get() const { return secret + c; }
};
struct Reuse : Hidden { char extra; };
static_assert(sizeof(Labelled) == 16);
static_assert(sizeof(Tagged) == 8);
static_assert(sizeof(Reuse) == 8);
struct Deep : Labelled { int more; int all() const { return total() + more + y; } };
int main()
{
    Labelled l;
    l.x = 1;
    l.y = 2;
    l.tag = 3;
    l.weight = 4;
    int r = l.total() - 13;           /* 3 + 6 + 4 */
    l.scale(2);
    r = r + (l.total() - 20) * 2;     /* 6 + 6 + 8 */
    Tagged t;
    t.x = 5;
    t.y = 6;
    r = r + (t.sum() - 11) * 4;
    Reuse u;
    u.set(9);
    u.extra = 7;
    r = r + (u.get() - 10) * 8 + (u.extra - 7) * 16;
    Deep d;
    d.x = 1; d.y = 1; d.tag = 1; d.weight = 1; d.more = 1;
    r = r + (d.all() - 7) * 32 + Labelled::origin() + (d.sum() - 2) * 64;
    return r;
}
/* [meta.unary.prop]: is_empty and is_aggregate with bases ([dcl.init.aggr]
   /1.4: public bases only), an empty class of empty bases one byte */
struct Other {};
struct Empties : Empty, Other {};
struct Private : private Point {};
static_assert(__is_empty(Empties));
static_assert(sizeof(Empties) == 1);
static_assert(!__is_empty(Private));
static_assert(__is_aggregate(Tagged));
static_assert(!__is_aggregate(Private));
static_assert(__is_standard_layout(Tagged));
static_assert(!__is_standard_layout(Labelled));
