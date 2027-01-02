/* __builtin_object_size of what malloc and calloc gave, asked in a function that is inlined, as a fortified
   memset does: too few bytes stop a correct program (Ruby's init_mark_stack), too many miss an overflow. */
/* vcc-flags: -O2 */
extern void abort(void);
extern void *malloc(__SIZE_TYPE__);
extern void *calloc(__SIZE_TYPE__, __SIZE_TYPE__);
struct object { int before[10]; int marks; int after[50]; };
__attribute__((always_inline)) static inline long most(void *p) { return __builtin_object_size(p, 0); }
__attribute__((always_inline)) static inline long least(void *p) { return __builtin_object_size(p, 2); }
void *volatile kept;

int main(int argc, char **argv)
{
    struct object *one = calloc(1, sizeof *one), *three = calloc(3, sizeof *three), *plain = malloc(sizeof *plain);
    char *unknown = malloc(argc * 100);
    kept = one, kept = three, kept = plain, kept = unknown;
    if (most(one) != 244 || most(&three->marks) != 692 || most(plain) != 244 || least(&plain->marks) != 204)
        abort();
    if (most(calloc(2, 20)) != 40 || most(unknown) != -1 || least(unknown) != 0)
        abort();
    return 0;
}
