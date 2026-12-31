//% test run
//% requires arch=aarch64
/* `.type NAME, #function`: '#' starts no comment on arm64 (libffi's sysv.S writes it) */
int printf(const char *, ...);
int seven(void);
#if defined(__aarch64__) && defined(__ELF__)
__asm__(".text\n"
        ".globl seven\n"
        ".type seven, #function\n"
        "seven: .cfi_startproc\n"
        "mov w0, #7\n"
        "ret\n"
        ".cfi_endproc\n"
        ".size seven, . - seven\n");
#else
int seven(void) { return 7; }
#endif
int main(void)
{
    printf("%d\n", seven());
    return 0;
}
