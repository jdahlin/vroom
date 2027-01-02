/* The text of an asm statement at file scope is in Apple's dialect on macOS: a section's own
 * directive, a comment after a `;`, a name with its underscore (as Stockfish has its networks). */
#ifdef __APPLE__
__asm__(".const_data\n"
        ".globl _table\n"
        ".p2align 2\n"
        "_table: ; two numbers\n"
        ".long 7, 8\n"
        ".cstring\n"
        ".globl _text\n"
        "_text: .asciz \"a;b\"\n");
extern const int table[2];
extern const char text[4];
#else
static const int table[2] = {7, 8};
static const char text[4] = "a;b";
#endif

int main(void)
{
    return !(table[0] == 7 && table[1] == 8 && text[0] == 'a' &&
             text[1] == ';' && text[2] == 'b' && !text[3]);
}
