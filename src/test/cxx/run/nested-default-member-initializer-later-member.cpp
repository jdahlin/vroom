/* [class.mem]/6: a default member initializer of a nested class is a
   complete-class context of the enclosing class too: it names a member
   declared later in the enclosing class (llvm's RegisterBankInfo::
   InstructionMapping, ID = InvalidMappingID) */
struct outer {
    struct inner {
        unsigned id = invalid;
        unsigned get() const { return id + later(); }
    };
    inner first;
    static const unsigned invalid = 41;
    static unsigned later() { return 1; }
};
int main()
{
    outer::inner i;
    outer o;
    return i.get() + o.first.get() == 84 ? 0 : 1;
}
