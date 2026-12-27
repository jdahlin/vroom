/* [over.literal]/1: a literal operator called by its name */
inline namespace S { int operator""_ba(const char *s, unsigned long n) { return n; } }
int main() { return operator""_ba("a", 0) + ::operator""_ba("a",0)+ (*&operator""_ba)("a",0);}
