// [ext:gnu_offsetof]: a subscript in the member-designator that is no
// constant: the offset is computed when the program runs.
struct Inner {
  char c;
  int v[3];
};
struct Outer {
  long head;
  Inner in[4];
  int grid[5][7];
};

__attribute__((noinline)) unsigned long at(int i, int j)
{
  return __builtin_offsetof(Outer, in[i].v[j]);
}

__attribute__((noinline)) unsigned long cell(int i, int j)
{
  return __builtin_offsetof(Outer, grid[i][j]);
}

int main()
{
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 3; j++)
      if (at(i, j) != __builtin_offsetof(Outer, in) + i * sizeof(Inner) +
                          __builtin_offsetof(Inner, v) + j * sizeof(int))
        return 1;
  if (cell(2, 3) != __builtin_offsetof(Outer, grid) + (2 * 7 + 3) * sizeof(int))
    return 2;
  if (__builtin_offsetof(Outer, grid[1][2]) != cell(1, 2))
    return 3;
  return 0;
}
