// two block-scope declarations of one name with different signatures are an overload set
int main() {
    int f(int);
    long f(long, int);
    return f(1) + (int)f(2L, 3) == 7 ? 0 : 1;
}
int f(int a) { return a + 1; }
long f(long a, int b) { return a + b; }
