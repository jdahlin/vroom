/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.new]/7: the bound of an array new-expression may be of unscoped
   enumeration type */
enum { kOutside = 3 };
enum Small : unsigned char { Two = 2 };

struct Writer {
    char *block;
    Writer() : block(new char[kSize]{}) {}
    enum { kSize = 4 };
};

int main()
{
    Writer writer;
    int *a = new int[kOutside]{1, 2, 3};
    int *b = new int[Two]{4, 5};
    int bad = writer.block[3] != 0 || a[2] != 3 || b[1] != 5;
    delete[] writer.block;
    delete[] a;
    delete[] b;
    return bad;
}
