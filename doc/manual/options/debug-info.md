# Debug information: `-g`

`-g` puts a description of your source in the object file, so that a debugger can show you lines, variables, and types instead of addresses.

Take this program:

```cpp
int square(int n) {
  int result = n * n;
  return result;
}

int main() {
  return square(7);
}
```

Compile it with `-g` and stop at the third line in gdb:

```console
$ v++ -g square.cpp -o square
$ gdb -q ./square
(gdb) break 3
(gdb) run
Breakpoint 1, square (n=7) at square.cpp:3
3	  return result;
(gdb) print result
$1 = 49
```

While you're looking for a bug, leave out `-O2`. An optimized program keeps variables in registers, reuses them, and moves code around, so the debugger may jump between lines or have no value to show. You can combine the two when a bug only shows up in the optimized program.

## Choose a DWARF version

DWARF is the format of the debug information. `v++` writes version 5. If an older tool can't read that, ask for another version:

```sh
v++ -gdwarf-4 square.cpp -o square
```

## Limits

`-g1` and `-gline-tables-only` ask for line numbers without variables, which makes smaller files. `v++` accepts both, but writes the same full information as `-g`. `-gsplit-dwarf` doesn't create a separate `.dwo` file; the information stays in the object, and `v++` warns you.
