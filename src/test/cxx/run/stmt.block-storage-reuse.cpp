/* [basic.stc.auto]/1, [stmt.dcl]/2: an object of a block ends with the block,
   so vcc's walker gives its storage to the objects of later blocks.  Each
   object here checks its own bytes when destroyed and keeps its address
   escaping, so two live objects given the same storage show up.  Exceptions
   through such blocks: src/test/eh/cxx_block_storage_reuse.cpp. */
static void *volatile sink;
__attribute__((noinline)) static void keep(void *p) { sink = p; }
static int failures, destroyed;

struct Guard {
    char bytes[32];
    char tag;
    explicit Guard(char t) : tag(t)
    {
        for (char &b : bytes)
            b = t;
        keep(this);
    }
    Guard(const Guard &) = delete;
    bool intact() const
    {
        for (char b : bytes)
            if (b != tag)
                return false;
        return true;
    }
    ~Guard()
    {
        if (!intact())
            failures++;
        for (char &b : bytes)
            b = 0;
        destroyed++;
    }
};

struct Small {
    long v[2];
    explicit Small(long x) : v{x, ~x} { keep(this); }
    ~Small()
    {
        if (v[1] != ~v[0])
            failures++;
        v[0] = v[1] = 0;
    }
};

/* sibling blocks, an object live across them */
static void siblings()
{
    Guard outer('o');
    {
        Guard a('a');
        Small s(1);
    }
    {
        Small t(2);
        Guard b('b');
        if (!outer.intact())
            failures++;
    }
    if (!outer.intact())
        failures++;
}

/* a loop re-entering its scope, break and continue leaving it */
static void loop()
{
    Guard before('x');
    for (int i = 0; i < 5; i++) {
        Guard in('0' + i);
        if (i == 1)
            continue;
        {
            Small s(i);
        }
        if (i == 3)
            break;
    }
    if (!before.intact())
        failures++;
}

/* lifetime-extended temporaries: they live as long as their reference */
static Guard make(char t) { return Guard(t); }
static void extended()
{
    const Guard &r = Guard('r');
    {
        const Guard &inner = make('i');
        Guard other('q');
        if (!r.intact() || !inner.intact())
            failures++;
    }
    {
        Guard after('z');
        Small s(9);
        if (!r.intact())
            failures++;
    }
    if (!r.intact())
        failures++;
}

/* goto out of a scope and into a later one */
static void jumps(int n)
{
    Guard live('g');
    {
        Guard a('a');
        if (n)
            goto later;
    }
    {
        Guard b('b');
    }
later:
    {
        Guard c('c');
        Small s(3);
        if (!live.intact())
            failures++;
    }
}

int main()
{
    siblings();
    loop();
    extended();
    jumps(0);
    jumps(1);
    if (failures)
        return 2;
    return destroyed == 0;
}
