// What unwinds on macOS: a function with a frame and a handler, a leaf without
// a frame, and one whose saves the compact encodings cannot describe.  The
// suite links the object too and looks each up in __TEXT,__unwind_info.
extern "C" int may_throw();

struct Guard {
    ~Guard();
};

extern "C" int caught(int a)
{
    Guard guard;
    try {
        return may_throw();
    } catch (int thrown) {
        return thrown + a;
    }
}

extern "C" int leaf(const int *p)
{
    return *p + 1;
}

asm(R"(
	.globl _odd
	.p2align 2
_odd:
	.cfi_startproc
	sub sp, sp, #32
	.cfi_def_cfa_offset 32
	str x25, [sp, #8]
	.cfi_offset w25, -24
	ldr x25, [sp, #8]
	add sp, sp, #32
	ret
	.cfi_endproc
)");

int main()
{
    int one = 1;
    return caught(leaf(&one));
}

Guard::~Guard() {}
extern "C" int may_throw()
{
    throw 7;
}
