/* A pointer to a typedef's type is described as one: a debugger's scripts know a program's objects by the name (CPython's
   gdb helper prints a `PyObject *`, and was told `struct _object *`). */
/* LEVELS -O0 -O2 */
/* WHATIS object count name node->next */
/* PRINT count node->value */
typedef struct object Object;
typedef unsigned long Count;
typedef char Character;
struct object {
    Object *next;
    long value;
};
long total;
__attribute__((noinline)) void show(Object *object, Count count, Character *name, struct object *node)
{
    __asm__ volatile("" : : "r"(object), "r"(count), "r"(name), "r"(node) : "memory"); /* STOP */
    total += (long)count;
}
int main(void)
{
    Object last = {0, 7}, first = {&last, 8};
    show(&first, 3, "x", &last);
    return total != 3;
}
