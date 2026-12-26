/* p = realloc(p, capacity * 2) in a comment */
const char *text = "realloc(p, 2 * cap)";
void grow(List *x)
{
    if (x->count == x->capacity) {
        x->capacity = x->capacity ? x->capacity * 2 : 8;
        x->p = static_cast<int *>(realloc (x->p, x->capacity * sizeof(int)));
    }
    size_t cap = 2 * x->capacity, ncap = 2 * lists::first.cap;
    while (cap < need)
        cap *= 2;
    x->caprun = x->caprun
                * 2;
    x->room = 20 * x->room + x->room * 24;
    x->p = my_realloc(x->p, landscape * 2, cap * sizeof(int));
    cap = capture.count * 2;
}
