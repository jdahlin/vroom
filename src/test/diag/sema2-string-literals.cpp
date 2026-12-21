/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [lex.string]: a string-literal's type in diagnostics, and what an
   unnamed class's type prints as */
int *number = "text";
const char *narrow = L"wide";
int integer = "a\n\"b\"";
enum Enum { enumerator };
Enum e = "x";
typedef struct {
    int a;
} Named;
Named named = "x";
char *writable = "x";
int *restrict_lost(int *__restrict *p)
{
    int **q = p;
    return *q;
}
