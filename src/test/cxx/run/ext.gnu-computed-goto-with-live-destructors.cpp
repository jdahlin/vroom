/* cxx-run-vflags: -fvir-cxx=only */
// [ext:gnu_labels_as_values]: a computed goto in the scope of objects with
// destructors, every target in their scope too (V8's regexp interpreter
// dispatches so with its registers and backtrack stack live): no
// destructor runs on the jump, each runs once when its scope ends
extern "C" int printf(const char *, ...);

static int destroyed = 0;
struct Tracked {
    int id;
    ~Tracked() { destroyed = destroyed * 10 + id; }
};

static int run(const unsigned char *code)
{
    Tracked outer{1};
    static const void *const table[] = {&&add, &&twice, &&done};
    int acc = 0;
    {
        Tracked inner{2};
        goto *table[*code];
    add:
        acc += 3;
        code++;
        goto *table[*code];
    twice:
        acc *= 2;
        code++;
        goto *table[*code];
    done:
        acc += outer.id + inner.id;
    }
    return acc;
}

int main()
{
    static const unsigned char program[] = {0, 1, 0, 2};
    int r = run(program);
    printf("%d %d\n", r, destroyed);
}
