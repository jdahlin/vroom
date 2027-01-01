# headers/cxx: the C++ standard library of vroom

`v++ -stdlib=vroom` takes these headers in the place of libstdc++'s and libc++'s (Linux only so far).  They exist to compile
fast.  The design, and what is written next: `doc/PLAN-std-library.md`.

A public header is a few lines; what it declares is in `__v/`, one file for each group that is always needed together.

| File | Has |
| --- | --- |
| `__v/traits.h` | `<type_traits>`, `size_t` and its like |
| `__v/utility.h` | `<utility>`, `<initializer_list>`, `integer_sequence`, `pair` |
| `__v/tuple.h` | `<tuple>` |
| `__v/base.h` | what the containers share: errors, growth |
| `__v/exception.h`, `__v/new.h`, `__v/stdexcept.h` | the headers of their names, and `<typeinfo>` |
| `__v/iterator.h` | `<iterator>` without the streams' iterators and C++20's concepts |
| `__v/memory.h` | allocators, and objects in raw storage |
| `__v/vector.h` | `<vector>`, without `vector<bool>` |
| `__v/string_view.h`, `__v/string.h` | the headers of their names, and `hash` |

What they declare and do not define is in `src/runtime/cxx/` (`libv++.a`).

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
9. The standard allocator is asked nothing: `if constexpr (__is_plain<_Al>)`.  Another one goes through `allocator_traits`.
