/* A static local belongs to its function: a function nothing uses, inline or
   with internal linkage, is not emitted, and neither are its static locals and
   their guards. */
int dynamic(int v) { return v; }

inline int unused_inline()
{
    static int guarded = dynamic(1);
    static const int constant = 2;
    return guarded + constant;
}
static int unused_internal()
{
    static int guarded = dynamic(3);
    return guarded;
}
namespace {
int unused_unnamed()
{
    static int guarded = dynamic(4);
    return guarded;
}
} // namespace
inline int used_inline()
{
    static int guarded = dynamic(5);
    return guarded;
}
inline auto &reference_to_unused = unused_inline;

int main()
{
    return used_inline() == 5 ? 0 : 1;
}
