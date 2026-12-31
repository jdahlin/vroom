# Type of `u8"text"`: `-fno-char8_t`

Since C++20, a text that starts with `u8` is made of `char8_t`, a type of its own. Before that, it was made of `char`. Old code often stops compiling because of it:

```cpp
const char *greeting = u8"Good morning";
```

```console
$ v++ -std=c++20 -c text.cpp
text.cpp:1:13: error: cannot initialize a variable of type 'const char *' with an lvalue of type 'const char8_t[13]' [dcl.init]
    1 | const char *greeting = u8"Good morning";
      |             ^
1 error generated.
```

`-fno-char8_t` gives you the old type, so you can move to C++20 first and change such lines later:

```sh
v++ -std=c++20 -fno-char8_t -c text.cpp
```

In new code, leave out `u8`. `v++` stores ordinary text as UTF-8 anyway.

`-fchar8_t` does the opposite, and gives you `char8_t` in C++17 and earlier. Use the same choice for the whole program: a function that takes a `const char8_t *` has another name in the object file than one that takes a `const char *`.
