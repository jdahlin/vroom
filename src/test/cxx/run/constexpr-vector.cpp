// [ext:gnu_vector_size] constexpr vectors the program reads at run time.
typedef int __attribute__((vector_size(16))) v4;

constexpr v4 add(v4 a, v4 b) { return a + b; }

extern constexpr v4 first = {1, 2, 3, 4};
extern constexpr v4 sum = add(first, first);
extern constexpr v4 negated = -first;

int sum_of(v4 v) { return v[0] + v[1] + v[2] + v[3]; }

int main() {
  constexpr v4 local = first * 3;
  static constexpr v4 kept = add(sum, first);
  if (sum_of(sum) != 20 || sum_of(negated) != -10)
    return 1;
  if (sum_of(local) != 30 || sum_of(kept) != 30)
    return 2;
  return 0;
}
