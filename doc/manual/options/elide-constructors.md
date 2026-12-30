# Copies on return: `-fno-elide-constructors`

When a function returns a local object, C++ lets the compiler build it directly where the caller wants it, without a copy. `-fno-elide-constructors` turns that off.

```cpp
#include <cstdio>

struct Image {
  Image() = default;
  Image(const Image &) { std::puts("copied"); }
};

Image load() {
  Image image;
  return image;
}

int main() {
  Image image = load();
}
```

Normally this prints nothing. With `-fno-elide-constructors` it prints `copied`.

It's a testing tool. If your program behaves differently with it, a copy constructor somewhere does something that a copy shouldn't. Since C++17 some copies are gone by the rules of the language, and no option brings those back.
