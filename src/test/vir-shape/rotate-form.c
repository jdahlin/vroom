// rotate-form: two shifts by counts that add up to the width and their or are one rotl (x86-64:
// roll), as salsa20's R macro writes it; counts that do not add up stay.
// ROW: rotate-form
// STAGE: rotate-form
// TARGETS: x64
// CHECK: rotl_or: = rotl v\d+, 7$
// CHECK: rotl_xor: = rotl v\d+, 19$
// CHECK-NOT: not_rotate: = rotl
unsigned rotl_or(unsigned a)
{
    return (a << 7) | (a >> 25);
}

unsigned long long rotl_xor(unsigned long long a)
{
    return (a >> 45) ^ (a << 19);
}

unsigned not_rotate(unsigned a)
{
    return (a << 7) | (a >> 24);
}
