// An assignment operator's right operand is evaluated before its left one,
// also when the operator is a function ([expr.ass]/1, [over.match.oper]/2:
// the operands are sequenced as for the built-in operator).  LLVM's
// LoopPeel: Map[I] = calculate(...), where calculate grows the map: the
// element's reference taken first pointed into the old storage.
static int order[16], n;
struct value {
    int v;
    value &operator=(const value &o) { v = o.v; return *this; }
};
struct plain { int v; };
struct counter { int v; };
static counter &operator+=(counter &c, const counter &o) { c.v += o.v; return c; }
static value values[2];
static plain plains[2];
static counter counters[2];
static value &left_value() { order[n++] = 1; return values[0]; }
static value right_value() { order[n++] = 2; return value{5}; }
static plain &left_plain() { order[n++] = 3; return plains[0]; }
static plain right_plain() { order[n++] = 4; return plain{6}; }
static counter &left_counter() { order[n++] = 5; return counters[0]; }
static counter right_counter() { order[n++] = 6; return counter{7}; }

/* a growing table: the element is found after the right operand grew it */
struct table {
    value *items = storage_a;
    int size = 0;
    value storage_a[1];
    value storage_b[4];
    value &operator[](int i) {
        if (i >= size) {
            if (i >= 1 && items == storage_a) {
                storage_b[0] = storage_a[0];
                items = storage_b;
            }
            size = i + 1;
        }
        return items[i];
    }
};
static table t;
static value grow() { t[2].v = 9; return value{3}; }

int main() {
    left_value() = right_value();
    left_plain() = right_plain();
    left_counter() += right_counter();
    if (order[0] != 2 || order[1] != 1 || order[2] != 4 || order[3] != 3 ||
        order[4] != 6 || order[5] != 5)
        return 1;
    if (values[0].v != 5 || plains[0].v != 6 || counters[0].v != 7)
        return 2;
    t[0] = grow();
    if (t.items[0].v != 3 || t.items[2].v != 9)
        return 3;
    return 0;
}
