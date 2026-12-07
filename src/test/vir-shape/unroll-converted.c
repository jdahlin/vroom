// unroll-converted: a loop whose body if-conversion made straight-line is unrolled.
// ROW: unroll-converted
// CHECK-NOT: main: ^b\d+\(
void abort(void);
struct s {
    int value;
    const char *string;
};
int main(void)
{
    for (int i = 0; i < 4; i++) {
        struct s *t = &(struct s){3, "hey there"};
        if (t->value != 3)
            abort();
        t->value = 4;
        if (t->value != 4)
            abort();
    }
    return 0;
}
