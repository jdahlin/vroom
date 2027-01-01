# Forgotten header: `-Wmissing-include`

With [`-stdlib=vroom`](../options/cxx-library.md), this error names a standard header that your program needs and doesn't include.

```cpp
#include <iostream>

int main() {
  std::vector<int> numbers = {1, 2, 3};
  std::cout << numbers.size() << "\n";
}
```

```console
$ v++ -stdlib=vroom -c numbers.cpp
numbers.cpp:4:8: error: 'vector' is declared in <vector>, which is not included [-Wmissing-include]
numbers.cpp:4:18: error: expected '(' or a braced-init-list after the simple-type-specifier ([expr.type.conv])
    4 |   std::vector<int> numbers = {1, 2, 3};
      |                  ^
2 errors generated.
```

Other libraries include many headers from each other, so a program can use a name without its header and never notice. vroom's headers include little, which makes them fast.

Add the header to fix it. `v++` puts this error first, since others often follow from it. When a file lacks several headers, you may have to compile more than once to see them all.

```cpp
#include <iostream>
#include <vector>

int main() {
  std::vector<int> numbers = {1, 2, 3};
  std::cout << numbers.size() << "\n";
}
```

When one of your headers uses a name and the program includes the standard header after it, the error says `which is included after this`. Include the standard header in the header that needs it.

Only `v++` has this error.

## Turn it on or off

It's on by default. With `-Wno-missing-include`, you get only the other errors. The file doesn't compile either way.
