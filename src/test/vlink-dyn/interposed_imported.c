/* definitions that a shared object has too: the library's own calls and data are the program's, when the program
   exports the name (a default, weak or strong definition), and nothing but the library refers to it */
#include <stdio.h>

int library_replaced(void);
int library_replaced_weak(void);
int library_kept(void);
int library_kept_hidden(void);
int library_counter(void);
void library_fill(void);

int replaced(void) { return 2; }
__attribute__((weak)) int replaced_weak(void) { return 2; }
__attribute__((visibility("hidden"))) int kept_hidden(void) { return 2; }
int counter = 10;
/* a common symbol smaller than the library's: the linker makes room for the larger.  (Assembly: v++ makes
   __attribute__((common)) an ordinary definition) */
__asm__(".comm wide, 4, 4");
extern int wide[1];

int main(void)
{
    printf("replaced %d\n", library_replaced());
    printf("replaced_weak %d\n", library_replaced_weak());
    printf("kept %d\n", library_kept());
    printf("kept_hidden %d of %d\n", library_kept_hidden(), kept_hidden());
    int seen = library_counter();
    printf("counter %d %d\n", seen, counter);
    library_fill();
    int *at = wide;
    __asm__("" : "+r"(at));
    printf("wide %d\n", at[15]);
    return 0;
}
