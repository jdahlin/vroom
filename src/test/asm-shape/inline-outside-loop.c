/*
 * A callee of a few statements is inlined where the call is in no loop as well, as clang does:
 * what is called there may be called from a loop elsewhere (Stanford/Towers' Move is Push(Pop())
 * and ran at 1.4 times clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: move: call\w*\s+pop
 */
struct cell {
    int size, next;
} cells[20];
int stack[4], unused;
void error(const char *);

int pop(int s)
{
    int next, size;

    if (stack[s] > 0) {
        size = cells[stack[s]].size;
        next = cells[stack[s]].next;
        cells[stack[s]].next = unused;
        unused = stack[s];
        stack[s] = next;
        return size;
    }
    error("nothing to pop");
    return 0;
}
int move(int from)
{
    return pop(from) + pop(from + 1);
}
