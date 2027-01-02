# C++ library: `-stdlib`

`-stdlib` chooses the C++ standard library.

```sh
v++ -stdlib=libc++ hello.cpp -o hello
```

On Linux, `v++` uses GCC's `libstdc++` by default. `libc++` comes from the LLVM project and is what macOS uses. `-stdlib=platform` means the default of the system.

Use the same library for everything you link together. A `std::string` from one isn't a `std::string` to the other, and a mix gives `undefined symbol` errors.

If `<iostream>` isn't found, install a library: on Debian and Ubuntu, `libstdc++-15-dev` or `libc++-dev`.

## vroom's own library

`-stdlib=vroom` takes the headers that come with vroom. They're written to compile fast, and they follow the standard. They aren't finished: a header that isn't there yet gives an error, and the library has no stable binary interface. It works on Linux, where it passes about 91% of the tests of the standard that come with `libc++` and that it has the headers for. A program links with `libc++abi`, so install `libc++abi-dev`.

Only `v++` can compile these headers. They use [extensions](../extensions.md) of vroom where they make it faster, and they don't try to work with other compilers.

What it has so far:

| About | Headers |
| --- | --- |
| Language support | `<compare>`, `<concepts>`, `<coroutine>`, `<exception>`, `<initializer_list>`, `<limits>`, `<new>`, `<source_location>`, `<typeindex>`, `<typeinfo>`, `<version>` |
| Errors | `<stdexcept>`, `<system_error>` |
| Utilities | `<any>`, `<bit>`, `<bitset>`, `<functional>`, `<memory>`, `<memory_resource>`, `<optional>`, `<ratio>`, `<scoped_allocator>`, `<tuple>`, `<type_traits>`, `<utility>`, `<variant>` |
| Strings | `<charconv>`, `<format>`, `<string>`, `<string_view>` |
| Input and output | `<filesystem>`, `<fstream>`, `<iomanip>`, `<ios>`, `<iosfwd>`, `<iostream>`, `<istream>`, `<locale>`, `<ostream>`, `<sstream>`, `<streambuf>`, `<syncstream>` |
| Containers | `<array>`, `<deque>`, `<forward_list>`, `<list>`, `<map>`, `<queue>`, `<set>`, `<span>`, `<stack>`, `<unordered_map>`, `<unordered_set>`, `<vector>` |
| Algorithms and numbers | `<algorithm>`, `<complex>`, `<execution>`, `<iterator>`, `<numbers>`, `<numeric>`, `<random>`, `<ranges>`, `<regex>`, `<valarray>` |
| Time and threads | `<atomic>`, `<barrier>`, `<chrono>`, `<condition_variable>`, `<future>`, `<latch>`, `<mutex>`, `<semaphore>`, `<shared_mutex>`, `<stop_token>`, `<thread>` |
| From C | `<cassert>`, `<cctype>`, `<cerrno>`, `<cfenv>`, `<cfloat>`, `<cinttypes>`, `<climits>`, `<clocale>`, `<cmath>`, `<csetjmp>`, `<csignal>`, `<cstdarg>`, `<cstddef>`, `<cstdint>`, `<cstdio>`, `<cstdlib>`, `<cstring>`, `<ctime>`, `<cuchar>`, `<cwchar>`, `<cwctype>` |

Of the ranges that C++23 added, only `std::views::zip` and `std::ranges::contains` are there. An algorithm with an execution policy, such as `std::execution::par`, runs in the thread that calls it. Streams take `char` and `wchar_t` with `std::char_traits`, and no character type of your own.

The iterators of `vector`, `string`, `span`, and `array` are pointers. In other libraries they're classes of `std`, and many programs count on that, so with this library `v++` accepts two things that the standard doesn't:

- `sort(v.begin(), v.end())` without `std::`. A call that has a pointer among its arguments, and finds no function of that name, is looked up in `std`.
- `++v.begin()`. `++` and `--` take a pointer that a function returns.

These headers include few others. If your program uses a name and doesn't include its header, `v++` gives an error that names the header to add: see [`-Wmissing-include`](../warnings/missing-include.md).
