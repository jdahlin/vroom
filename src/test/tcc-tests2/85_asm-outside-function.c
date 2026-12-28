/*% skip when=os:emscripten why=inline assembly of x86-64 and arm64 */
#if defined __leading_underscore || defined __APPLE__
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
