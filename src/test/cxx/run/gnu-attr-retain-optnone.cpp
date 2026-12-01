// [ext.gnu]: recognize GNU/clang retain and optnone function attributes.

__attribute__((used, retain, optnone, visibility("default"))) int f(int x) {
    return x + 1;
}

int main() {
    if (f(41) != 42)
        return 1;
    return 0;
}
