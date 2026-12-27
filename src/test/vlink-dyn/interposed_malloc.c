/* a program's own malloc: the C library's functions that allocate (strdup) call it, and memory they got
   comes back to the program's free */
#include <stdio.h>
#include <string.h>

static _Alignas(16) char pool[1 << 20];
static size_t used;
static int allocated, freed, foreign;

void *malloc(size_t n)
{
    void *p = pool + used;
    used += (n + 15) & ~(size_t)15;
    allocated++;
    return p;
}
void *calloc(size_t n, size_t size) { return malloc(n * size); }
void *realloc(void *old, size_t n)
{
    char *p = malloc(n);
    for (size_t i = 0; old && i < n && (char *)old + i < p; i++)
        p[i] = ((char *)old)[i];
    return p;
}
void free(void *p)
{
    if (!p)
        return;
    freed++;
    if ((char *)p < pool || (char *)p >= pool + sizeof pool)
        foreign++;
}

int main(void)
{
    int before = allocated;
    char *copy = strdup("copied");
    int by_strdup = allocated - before;
    before = freed;
    free(copy);
    printf("strdup: %d allocated, %d freed, %d foreign\n", by_strdup, freed - before, foreign);
    return 0;
}
