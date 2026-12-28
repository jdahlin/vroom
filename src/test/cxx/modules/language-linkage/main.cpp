import linked;
int main() {
    if (n::friends_first() != 20) return 1;
    if (n::friends_last() != 20) return 2;
    if (n::Held().g() != 10) return 3;
    if (n::imported() != 14) return 4;
    if (attached(0) != 1 || attached(7) != 7) return 5;
    if (n::locals() != 24) return 6;
    return 10 * n::names();
}
