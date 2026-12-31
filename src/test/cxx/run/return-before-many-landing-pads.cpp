/* cxx-run-flags: -std=c++20 */
/* A return followed by a landing pad for each of ten scopes, whose shared cleanup does nothing but resume: arm64 left
   the return out, and the function ran on into _Unwind_Resume */
int count;

struct Guard {
    int *counter;
    ~Guard() {}
};

[[gnu::noinline]] void add(int value) { count += value; }

[[gnu::noinline]] void ten_scopes(int value) {
    { Guard guard{&value}; add(1); }
    { Guard guard{&value}; add(2); }
    { Guard guard{&value}; add(3); }
    { Guard guard{&value}; add(4); }
    { Guard guard{&value}; add(5); }
    { Guard guard{&value}; add(6); }
    { Guard guard{&value}; add(7); }
    { Guard guard{&value}; add(8); }
    { Guard guard{&value}; add(9); }
    { Guard guard{&value}; add(10); }
}

int main() {
    ten_scopes(1);
    return count == 55 ? 0 : 1;
}
