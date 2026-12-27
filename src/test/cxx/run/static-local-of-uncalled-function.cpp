// [stmt.dcl]/4: a static local that only a member of a local class names, of a function that is never called but whose
// return type is used: the variable is defined, with its initial value.

static auto make() {
    static int number = 5;
    struct Local {
        int get() { return number; }
    };
    return Local{};
}

int main() {
    decltype(make()) local;
    return local.get() - 5;
}
