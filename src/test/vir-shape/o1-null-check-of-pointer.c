// -O1: a pointer held against a null of another type is compared itself.  Its address as an integer
// was a second value beside it: a mov in front of the test (Stanford/Treesort, the 0 of `nil`).
// ROW: none
// LEVEL: -O1
// STAGE: redundant-extensions
// CHECK-NOT: value: p2i
// COUNT: value: icmp\.(eq|ne) v[0-9]+, 0x0: 1
struct node {
    struct node *next;
    int value;
};
int value(struct node *p)
{
    struct node *q = p->next;

    if (q != 0 && q->value)
        return q->value + 1;
    return 2;
}
