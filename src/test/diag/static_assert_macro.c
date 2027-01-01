/* A failed assertion whose condition is a macro's: its text is not the source's */
#define EXPECT(x) _Static_assert((x) == 1, "expected one")
EXPECT(2 + 3);
#define SMALL sizeof(int) == 2
_Static_assert(SMALL, "small");
#define SAME(a) a
_Static_assert(SAME(sizeof(int) == 2), "whole in the argument");
_Static_assert(sizeof(int) == SAME(2), "part");
_Static_assert(__has_builtin(__builtin_nope), "a \"quoted\" name\\");
