/* [temp.expl.spec]/5: a member template of an explicitly specialized class
   defined outside it with its own template-head alone (V8's
   ExternalEntityTableCompactionTraits) */
template <class E> struct Traits;
struct En {};
template <> struct Traits<En> {
    template <typename Table> static int Free(Table *t, int i);
    static int plain(int i);
};
int Traits<En>::plain(int i) { return i + 1; }
template <typename Table>
int Traits<En>::Free(Table *t, int i) { return *t + i; }
int main() { int x = 40; return Traits<En>::Free(&x, 2) != 42 || Traits<En>::plain(1) != 2; }
