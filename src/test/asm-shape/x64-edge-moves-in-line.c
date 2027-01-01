/* What a value needs on one way out of a branch (a reload, a move) stands behind the branch where that way goes to the
 * next block or back to the loop's top, or where the other way does not follow either.
 *
 * Why: such moves stood behind the function's end, two jumps for one instruction.  CPython's json encoder did so for
 * each element of a list.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2 -O3
 * the way to the next block:
 * MATCH: encode: call\S*\s+put\S*\n\ttestl\t%eax, %eax\n\tj(l|s)\t\S+\n(\.L\S+\n)?\tmovq\t[0-9]*\(%rsp\)
 * neither way goes to the next block: the moves, then the jump
 * MATCH: last_of: testq\t%rsi, %rsi\n\tje\t\S+\n\tleaq\t\S+, %rcx\n\tjmp\t\S+\n\.L\S+\n\tmovq
 * back to the loop's top, and the way out is next
 * MATCH: last_of: testq\t%r\S+, %r\S+\n\tje\t(\.L\S+)\n\tleaq\t\S+, %rcx\n\tjmp\t\S+\n\1:
 */
#include <stdarg.h>

struct object {
    unsigned count;
    void *items[4];
};
int put(void *, void *);
int encode_one(void *, void *, struct object *, long, void *);
void failed(void *);
void drop(struct object *);
int encode(void *s, void *writer, struct object **o, long n, long level,
           void *cache, void *separator, void *owner)
{
    for (long i = 0; i < n; i++) {
        struct object *each = o[i];
        each->count++;
        if (i) {
            if (put(writer, separator) < 0) {
                drop(each);
                goto bail;
            }
        }
        if (encode_one(s, writer, each, level, cache)) {
            failed(owner);
            drop(each);
            goto bail;
        }
        drop(each);
    }
    return 0;
bail:
    failed(cache);
    return -1;
}

void last_of(int num, ...)
{
    va_list ap;
    for (int i = 0; i < 2; i++) {
        va_start(ap, num);
        while (1) {
            char *end = va_arg(ap, char *);
            if (!end)
                break;
        }
        va_end(ap);
    }
}
