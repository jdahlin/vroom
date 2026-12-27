// A store at p + 16 is not in an int variable, whose four bytes p's object would have to be, nor is
// a store of four bytes in a char: so what every round stores in those variables is stored when the
// loop ends, as clang does ([expr.add]/4; Dhrystone/dry stores four globals a round).  A store that
// could be in the variable keeps its loop's stores.
// ROW: sink-loop-stores
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: rotate-loops
// COUNT: field: store.4 @count: 1
// COUNT: field: load.4u @count: 0
// COUNT: letter: store.1 @flag: 1
// COUNT: first: = load.4u: 1
// COUNT: before: = load.4u: 1
int count;
char flag;
struct record {
    struct record *next;
    int kind, number, value;
};

void field(struct record *p, int n)
{
    count = 0;
    for (int i = 0; i < n; i++) {
        count += 3;
        p->value = i;
        p = p->next;
    }
}
void letter(int *p, int n)
{
    for (int i = 0; i < n; i++) {
        flag = !flag;
        *p = i * n;
    }
}

/* (p may be &count) */
void first(int *p, int n)
{
    for (int i = 0; i < n; i++) {
        count += 3;
        p[0] = i;
    }
}
/* (p may be &count + 1) */
void before(int *p, int n)
{
    for (int i = 0; i < n; i++) {
        count += 3;
        p[-1] = i;
    }
}
