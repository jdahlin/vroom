// eh-std: -std=c++20
// a label inside a handler, jumped to there by goto and goto *&&label: the
// objects around the try block stay ([stmt.jump]/2)
static int dead;

struct Counted {
    ~Counted()
    {
        ++dead;
    }
};

__attribute__((noinline)) int handled()
{
    Counted c;
    try {
        throw 1;
    } catch (...) {
        goto *&&computed;
    computed:
        goto written;
    written:
        return dead;
    }
}

int main()
{
    return handled() || dead != 1;
}
