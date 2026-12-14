#include <assert.h>
#include "codegen/opt/mulconst.cpp"
namespace codegen
{
namespace
{
uint64_t state = UINT64_C(0x948e612f6c010757);
uint64_t next()
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}
} // namespace
int test_main()
{
    for (unsigned bits=32;bits<=64;bits+=32) {
        for (unsigned k=0;k<32;k++) {
            unsigned shift=em_mulconst(bits,k);
            assert(!!shift == (k==3 || k==5 || k==9));
            if (!shift) continue;
            for (unsigned n=0;n<4000;n++) {
                uint64_t x=next(), got=x+(x<<shift), expected=x*k;
                if (bits==32) got=static_cast<uint32_t>(got), expected=static_cast<uint32_t>(expected);
                assert(got==expected);
            }
        }
    }
    assert(!em_mulconst(0,3) && !em_mulconst(8,3) && !em_mulconst(128,3));
    assert(em_mulconst(32,((__int128)1<<32)+3)==1);
    assert(em_mulconst(64,((__int128)1<<64)+5)==2);
    assert(em_mulconst(32,-((__int128)1<<32)+9)==3);
    assert(!em_mulconst(64,-1));
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
