/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
/*% xfail when=os:darwin bug=T-darwin-vtest */
#ifdef __leading_underscore
# define _ "_"
#else
# define _
#endif

extern int printf (const char *, ...);
extern void vide(void);
__asm__(_"vide: ret");

int main() {
    vide();
    printf ("okay\n");
    return 0;
}
