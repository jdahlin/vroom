// [class.copy.elision]/3, [class.copy.ctor]/8: returning a local variable of a
// class with an implicitly-declared move constructor (non-trivial member).

struct Member {
    int x = 0;
    Member() = default;
    Member(int v) : x(v) {}
    Member(Member &&o) noexcept : x(o.x) { o.x = -1; }
    Member(const Member &o) : x(o.x + 100) {}
};

struct Stats {
    Member m;
};

Stats make_stats() {
    Stats s;
    s.m.x = 7;
    return s;
}

int main() {
    Stats s = make_stats();
    if (s.m.x != 7)
        return 1;
    return 0;
}
