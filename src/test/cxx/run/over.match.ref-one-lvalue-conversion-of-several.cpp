/* [over.match.ref]/1.1, [dcl.init.ref]/5.1.2: a non-const lvalue
   reference to a pointer binds a class object through its one conversion
   function yielding an lvalue (operator const char *&()), beside one
   yielding a prvalue: the object's own pointer is changed (V8's
   LocalCursor passed to ScanUpTo8MoreDecimalDigits in json-parser.cc) */
struct Cursor {
  const char *p;
  operator const char *&() { return p; }
  operator const char *() const { return p; }
};
void advance(const char *&q, int n) { q += n; }
int main() {
  const char s[] = "abcd";
  Cursor c{s};
  advance(c, 2);
  if (*c.p != 'c') return 1;
  return 0;
}
