/* diag-flags: -std=c23 */
#pragma pack(0'1)
struct s { char c; int i; };
_Static_assert(sizeof(struct s) == 5, "packed");
