/* A program with pages of pointers, more zeros behind them than the file holds, and a symbol table that is longer than
 * the zeros.  dyld has the kernel map and relocate as many pages of a segment as the header of its fixups counts; when
 * that was the segment's size in memory, the zeros were the next bytes of the file (CPython crashed as it started).
 * Linked with -Wl,-stack_size,1000000: 16 MB of stack, in hexadecimal, not the system's 8. */
#include <pthread.h>
#include <stdio.h>

#define FOUR(name) name##0, name##1, name##2, name##3
#define SIXTEEN(name) FOUR(name##0), FOUR(name##1), FOUR(name##2), FOUR(name##3)
#define SIXTY_FOUR(name) SIXTEEN(name##0), SIXTEEN(name##1), SIXTEEN(name##2), SIXTEEN(name##3)
#define MANY(name)                                                                                                     \
    SIXTY_FOUR(name##0), SIXTY_FOUR(name##1), SIXTY_FOUR(name##2), SIXTY_FOUR(name##3), SIXTY_FOUR(name##4),           \
        SIXTY_FOUR(name##5), SIXTY_FOUR(name##6), SIXTY_FOUR(name##7), SIXTY_FOUR(name##8), SIXTY_FOUR(name##9)

enum { PAGE = 16384, PAGES = 24, ZEROS = 4 * PAGE / sizeof(long) };

int MANY(a_symbol_with_a_rather_long_name_), MANY(another_symbol_with_a_rather_long_name_);

static int seven = 7;
#define AT(page) [(page) * (PAGE / sizeof(int *))] = &seven
static int *pointers[PAGES * PAGE / sizeof(int *)] = {AT(0),  AT(1),  AT(2),  AT(3),  AT(4),  AT(5),  AT(6),  AT(7),
                                                      AT(8),  AT(9),  AT(10), AT(11), AT(12), AT(13), AT(14), AT(15),
                                                      AT(16), AT(17), AT(18), AT(19), AT(20), AT(21), AT(22), AT(23)};
static long zeros[ZEROS];

int main(void)
{
    long *volatile all = zeros;
    int **volatile held = pointers;
    for (int i = 0; i < (int)ZEROS; i++)
        if (all[i]) {
            printf("zeros[%d] is %lx\n", i, all[i]);
            return 1;
        }
    for (int i = 0; i < PAGES; i++)
        if (*held[i * (PAGE / sizeof(int *))] != 7)
            return 2;
    if (pthread_get_stacksize_np(pthread_self()) < 0x1000000 - 2 * PAGE)
        return 3;
    return 0;
}
