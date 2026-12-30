/* An index that is a few bits of an address is not sign-extended again, and a choice between equal values is none.
 *
 * Why: CPython's address_in_range (each PyObject_Free) takes three indexes from a pointer, each converted to int;
 * clang extends none of them.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * NO-OPERAND: entry: ^\tmovslq
 * NO-OPERAND: null_or: ^\tcmov
 */
struct entry { int low, high; };
int entry(struct entry *const *top, unsigned long address)
{
    int first = (int)(address >> 49);
    int second = (int)((address >> 20) & 0x3fff);
    return top[first][second].high;
}
const char *null_or(const char *p) { return p == 0 ? 0 : p; }
