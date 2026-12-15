// vectorize: the vector loop holds two vector iterations (the count is a multiple of eight
// elements; the scalar loop after it takes up to seven): the offset steps 32 bytes a trip and
// the second copy's offset is the first's plus 16.
// ROW: vectorize
// STAGE: vectorize
// CHECK: add_one: add v\d+, 16
// CHECK: add_one: add v\d+, 32
// CHECK-NOT: add_one: add v\d+, 4$
void add_one(int *restrict a, const int *b, int n)
{
    for (int i = 0; i < n; i++)
        a[i] = b[i] + 1;
}
