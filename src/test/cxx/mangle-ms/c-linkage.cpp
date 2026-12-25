extern "C" int api(int a) { return a; }
extern "C" { int variable = 3; }
int main() { return api(variable) - 3; }
// MANGLE: api
// MANGLE: variable
// MANGLE: main
