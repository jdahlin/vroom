# Size of types: `-fshort-enums` and `-fpack-struct`

These options change how much room types take. All code that shares such a type has to agree on it, including the libraries you link, so use them only when a system or a file format demands it.

```cpp
#include <cstdio>

enum Color { red, green };
struct Entry { char tag; int value; };

int main() {
  std::printf("%zu %zu %zu\n", sizeof(Color), sizeof(wchar_t), sizeof(Entry));
}
```

| Option | Prints | Effect |
| --- | --- | --- |
| none | 4 4 8 | |
| `-fshort-enums` | 1 4 8 | an enumeration is as small as its values allow |
| `-fpack-struct` | 4 4 5 | no space between members |
| `-fpack-struct=2` | 4 4 6 | members start at even addresses at most |

The compiler leaves space between members so that each one starts at an address the processor reads quickly. Packing takes that space away, as here with one more member:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/structure-layout.svg"
</figure>

For one type in your own code, use `enum Color : char` or `__attribute__((packed))` instead. Those change only what you name.

`-mms-bitfields` lays bit-fields out as Microsoft's compiler does: two share memory only if their types have the same size. It's the default when you compile for MinGW. `__attribute__((ms_struct))` and `__attribute__((gcc_struct))` choose for one type.

`-fshort-wchar` makes `wchar_t` an unsigned type of 16 bits, as on Windows. The C and C++ libraries of Linux expect 32 bits, so don't give them such strings.
