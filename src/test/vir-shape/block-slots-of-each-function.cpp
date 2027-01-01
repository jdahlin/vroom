// The places proposed for a block's slots start at 0 in every function.  They
// started where the constructor before had left them, so that the slots of two
// blocks that are never live together were rounded apart and did not overlap
// (SPEC-vir.md 6.8: slots whose proposed places overlap may share bytes).
// ROW: none
// TARGETS: x64 a64
// FLAGS:
// CHECK: _Z10two_blocksi: slot .* size 16 align 16 hint 0
// CHECK: _Z10two_blocksi: slot .* size 4 align 1 hint 0
struct Four {
    char a[4];
    Four(int);
    ~Four();
};
struct alignas(16) Wide {
    char a[16];
    Wide(int);
    ~Wide();
};
struct Before {
    int x;
    Before(int i);
};
int use(const Four &);
Before::Before(int i) : x(use(Four(i))) {}
void two_blocks(int i)
{
    if (i) {
        Wide wide(i);
    } else {
        Four four(i);
    }
}
