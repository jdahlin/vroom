//% flags -fexceptions
/* [except.ctor]/1, [ext:clang_vla]: the storage of a variable length array is released when an exception
   leaves its block for a handler of the same function (200000 arrays of 4000 bytes are not on an 8 MB
   stack at once), also from a nested block, past an object with a destructor and thrown again */
int destroyed;
struct Counts {
    ~Counts() { destroyed++; }
};
void fill(char *p)
{
    p[0] = 1;
    throw 1;
}
int main()
{
    int caught = 0;
    for (int i = 0; i < 200000; i++) {
        try {
            char bytes[i % 7 + 4000];
            fill(bytes);
        } catch (int) {
            caught++;
        }
    }
    for (int i = 0; i < 100000; i++) {
        try {
            char outer[i % 5 + 4000];
            outer[1] = 0;
            try {
                Counts counts;
                char inner[i % 3 + 4000];
                fill(inner);
            } catch (int) {
                caught++;
                if (outer[1] != 0)
                    return 1;
                throw;
            }
        } catch (...) {
            caught++;
        }
    }
    if (caught != 400000 || destroyed != 100000)
        return 2;
    return 0;
}
