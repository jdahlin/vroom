// [basic.scope.hiding]/2: an enumeration name and a data member of one name in
// one class (the member declared first): the member hides the enumeration,
// which an elaborated-type-specifier still names (LLVM's IHexRecord with
// the member Type and enum Type)
struct Record {
    unsigned short Type;
    static int kind(unsigned char T) { return T + 1; }
    enum Type { Data = 0, EndOfFile = 1, Extended = 4 };
    enum Type next(enum Type t) const
    {
        if (t == Data)
            return EndOfFile;
        return Extended;
    }
};
int main()
{
    Record r;
    r.Type = 7;
    if (r.Type != 7)
        return 1;
    if (Record::kind(Record::EndOfFile) != 2)
        return 2;
    if (r.next(Record::Data) != Record::EndOfFile)
        return 3;
    enum Record::Type t = Record::Extended;
    if (t != 4)
        return 4;
    return 0;
}
