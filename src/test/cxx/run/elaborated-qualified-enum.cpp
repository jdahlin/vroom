// [dcl.type.elab], [basic.lookup.elab]/3: an elaborated-enum-specifier with a
// nested-name-specifier (BoringSSL's spake2 state)
extern "C" int printf(const char *, ...);
namespace n {
enum class state { none, ready };
enum plain { first, second };
} // namespace n
struct holder {
    enum n::state s;
    enum n::plain p;
};
int main()
{
    holder h = {n::state::ready, n::second};
    enum ::n::state copy = h.s;
    printf("%d %d\n", static_cast<int>(copy), h.p);
    return copy != n::state::ready || h.p != 1;
}
