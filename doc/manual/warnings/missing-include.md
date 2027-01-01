# Forgotten header: `-Wmissing-include`

With [`-stdlib=vroom`](../options/cxx-library.md), this warning names a standard header that your program needs and doesn't include.

```cpp
#include <iostream>

int main() {
  std::vector<int> numbers = {1, 2, 3};
  std::cout << numbers.size() << "\n";
}
```

```console
$ v++ -stdlib=vroom -c numbers.cpp
numbers.cpp:4:8: warning: 'vector' is declared in <vector>, which is not included [-Wmissing-include]
1 warning generated.
```

Other libraries include many headers from each other, so a program can use a name without its header and never notice. vroom's headers include little, which makes them fast. When a file fails to compile for this reason, `v++` compiles it again with the missing headers included first, and the file builds.

Add the header to fix it. That also makes the file compile faster, since `v++` then reads it once.

```cpp
#include <iostream>
#include <vector>

int main() {
  std::vector<int> numbers = {1, 2, 3};
  std::cout << numbers.size() << "\n";
}
```

`v++` does the same for a header that comes too late, when one of your headers uses a name and the program includes the standard header after it. The warning then says `which is included after this`.

Only `v++` has this warning.

## Turn it on or off

It's on by default. `-Wno-missing-include` turns it off, and the file still builds. `-Werror=missing-include` makes it an error.
