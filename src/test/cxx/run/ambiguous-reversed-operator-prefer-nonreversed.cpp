// [over.match.oper], [impl.clang]: an ambiguity between a non-reversed and a
// reversed operator== candidate is resolved for the non-reversed candidate.

struct Iter {
    int i;
    bool operator==(Iter &other) const { return i == other.i; }
};

int main() {
    Iter a{1}, b{2};
    if (!(a != b))
        return 1;
    if (a == b)
        return 2;
    return 0;
}
