# headers/cxx: the C++ standard library of vroom

`v++ -stdlib=vroom` takes these headers in the place of libstdc++'s and libc++'s (Linux only so far).  They exist to compile
fast.  The design, and what is written next: `doc/PLAN-std-library.md`.

A header is one file, without a wrapper.  Only what several headers share is in `__v/`.

| File | Has |
| --- | --- |
| `__v/traits.h` | `<type_traits>`, `size_t` and its like |
| `__v/utility.h` | `<utility>`, `<initializer_list>`, `integer_sequence`, `pair` |
| `<tuple>` | `<tuple>` |
| `__v/base.h` | what the containers share: errors, growth |
| `__v/exception.h`, `<new>`, `<stdexcept>` | the headers of their names, and `<typeinfo>` |
| `__v/iterator.h`, `<iterator>` | what the containers need of it; that and the iterators of the streams |
| `__v/compare.h` | the classes of `<=>` and what containers need of them; `<compare>` adds the concepts and the orders (`strong_order`, ...) |
| `__v/iterator_concepts.h`, `__v/range_access.h`, `__v/range_compare.h` | C++20's concepts of iterators and ranges, and what is built on them: `<iterator>` |
| `__v/subrange.h`, `<ranges>` | `view_interface` and `subrange`, which the algorithms need, and the other views |
| `__v/range_algorithms.h`, `__v/range_memory.h` | the algorithms of `std::ranges` in `<algorithm>` and `<memory>` |
| `<limits>`, `__v/operations.h` | `<limits>`; `plus`, `less`, ... |
| `__v/memory.h` | allocators (one with a `reallocate()` is asked to make a vector of bytes larger, an extension), and objects in raw storage |
| `__v/uses_allocator.h`, `<scoped_allocator>`, `<memory_resource>` | construction with an allocator; the headers of their names |
| `__v/concepts.h` | `<concepts>` |
| `__v/errc.h` | `errc`, which `<system_error>` and `<charconv>` share |
| `__v/unique_ptr.h`, `__v/shared_ptr.h` | the rest of `<memory>` |
| `<functional>`, `<optional>`, `<variant>` | the headers of their names |
| `<array>`, `<vector>`, `<deque>`, `__v/list.h` | the headers of their names; `list.h` has `<forward_list>` too |
| `__v/bits.h`, `__v/vector_bool.h`, `<bitset>` | sequences of bits |
| `__v/node.h` | what the containers of nodes share, and how containers compare |
| `__v/tree.h`, `__v/hash_table.h` | `<map>` and `<set>`; the unordered ones |
| `__v/queue.h` | `<queue>` and `<stack>` |
| `__v/ordered.h`, `<algorithm>`, `<numeric>` | `<algorithm>` (`ordered.h`: what takes a comparison) and `<numeric>` |
| `<string_view>`, `<string>` | the headers of their names, and `hash` |
| `__v/memory_order.h` | `memory_order`, for `<atomic>` and `<memory>` |
| `<cxxabi.h>` | the C++ ABI's run-time functions, `abi::__cxa_demangle` among them |
| `<atomic>`, `__v/chrono.h`, `<system_error>` | the headers of their names, and `<ratio>`; of `<chrono>` the durations and clocks |
| `__v/calendar.h`, `__v/time_zone.h`, `__v/time_text.h`, `__v/time_read.h`, `__v/time_formatter.h` | C++20's `<chrono>`: dates and times of day; the other clocks and time zones; how all of them are streamed, read and formatted |
| `<iosfwd>`, `<streambuf>`, `<ios>`, `<ostream>`, `<istream>`, `<iostream>`, `<sstream>`, `<fstream>`, `<iomanip>`, `__v/quoted.h` | the streams: declared here, defined for `char` and `wchar_t` in `libv++.a` |
| `__v/string_streams.h` | the members of `<sstream>`'s classes, held until a program names one; `libv++.a` has them for `char` and `wchar_t` |
| `<syncstream>` | the header of its name: the text waits in a string, and one lock for each buffer in use orders who writes it |
| `<execution>` | the policies, and the algorithms that take one: each runs in the thread that calls it |
| `__v/zip.h` | C++23's `zip_view`, held until a program names it |
| `<format>` | the header of its name: an array of the arguments, and the check of the format string; one function of `libv++.a` formats all of the standard's types |
| `<filesystem>` | the header of its name, for POSIX: a path is its characters alone, and only what takes a source of another type is a template |
| `__v/locale.h`, `<locale>`, `__v/facets.h` | the locale; the facets that the streams use; those of numbers, times, money and messages, which the streams call only where a program has its own |
| `<version>` | what the library has, as macros; every header has them by way of `__v/traits.h` |
| `<cmath>`, `<math.h>`, `<cstdlib>`, `<stdlib.h>`, `__v/abs.h`, `<cstring>`, ... | C's headers; `<math.h>` is our own, since libc's is slow to read |
| `__v/mutex.h`, `__v/condition.h`, `__v/stop_token.h`, `__v/thread.h` | `<mutex>` and `<shared_mutex>`; `<condition_variable>`; `<stop_token>`; `<thread>` |
| `<any>`, `<barrier>`, `<bit>`, `<charconv>`, `<complex>`, `<coroutine>`, `<future>`, `<latch>`, `<numbers>`, `<random>`, `<regex>`, `<semaphore>`, `<source_location>`, `<span>`, `<typeindex>`, `<valarray>` | the headers of their names; what does not depend on a type is in `libv++.a` |

What they declare and do not define is in `src/runtime/cxx/` (`libv++.a`).

## For vroom alone

These headers are compiled by `v++` and by no other compiler, and only by the `v++` that they come with.  So there is no
portability to another compiler, no compatibility with an older version of the headers or of their binary interface, and no
question whether the compiler has a feature: no `__has_builtin`, `__has_feature`, `__clang__` or `__GNUC__`.  What would be
slow or long in C++ is made an extension of vroom, and the headers use it as if the language had it.

Two things still choose what is there: the edition (`__cplusplus`), because the standard says so, and the options
`-fno-exceptions` and `-fno-rtti`, because a program that is compiled with them has no `throw` and no `typeid`.

## Performance decides

For each cost, in this order: do not do it at all; do less of it; do it faster.  The place for that is the header, an
extension that the header names, or the compiler itself, whichever gives most; usually it is a combination.  So a header is
measured when it is written (front end and `-O0 -c`, against libc++ and libstdc++), and a declaration that is slower to read
than it should be is a fault of the compiler to look into, not something to live with.

What few programs use of a header, and is used by its name, is in a file of its own that waits until a program has one of
the names:

```
#pragma vroom contains chrono: year month day 0y
#include <__v/calendar.h>
```

A name is meant as `chrono::year`, or as `year` once a using-directive or an alias has opened the namespace; `*` is all of a
namespace, and `0y` a literal that ends so (`frontend/pp/contained.cpp`).  What takes effect without its name, such as an
operator on a type that is always there or a specialization, must not wait.  Our own headers include what they use.

## Rules

1. Everything is in `std::__v1`, an inline namespace, but for what the C++ ABI's run time shares with us or the compiler
   looks for by name (`initializer_list`, `type_info`, `exception`, `align_val_t`, ...).
2. Written from the standard, each choice with its paragraph; not from another library's source.
3. A question about a type is a builtin of the compiler in a variable or an alias, `__is_same(T, U)`.  Inside the library the
   builtin is used itself, never `is_same<T, U>::value`, which makes a class for each question.
4. Each type and each template has to earn its place, since a program makes one for each of its own types.  A chain of templates costs each time it is used.  A function does its work itself; `static_cast<T &&>(x)` stands where
   `forward<T>(x)` would.
5. No header includes one of libc's but those whose synopsis is C's (`<cstdio>`).
6. Names are `__lower_case`; every name a program could define as a macro is reserved.
7. A header that is not finished leaves out the part, so that its use is an error.  Nothing is declared and not defined.
8. A container guards itself: a constructor that makes objects delegates to one that does not, so `~vector` ends what is
   there when one throws.  No guard classes.
9. An iterator of elements that lie side by side is a pointer, which costs no class.  Programs count on a class of `std`, so
   the compiler, with this library, takes `++` and `--` of a pointer that any function returns (`++v.begin()`), and looks in
   `std` for an unqualified call that has a pointer among its arguments and finds nothing else (`sort(v.begin(), v.end())`).
   That lookup is not made where a failure only takes a candidate away (SFINAE, a constraint).
10. The standard allocator is asked nothing: `if constexpr (__is_plain<_Al>)`.  Another one goes through `allocator_traits`.
    The standard deleter is not called either: `__deletes_plainly<_Dp>`.  Both are false for a program's specialization, and
    the deleter's for a class that only its deleter may delete.
