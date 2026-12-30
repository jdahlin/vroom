# Rust: `--edition`, `--test`, and others

`v++` can compile some Rust. This is an experiment, and most existing crates don't build. The options below are named after those of `rustc`.

```rust
fn main() {
    println!("Hello");
}
```

```console
$ v++ hello.rs -o hello
$ ./hello
Hello
```

| Option | Effect |
| --- | --- |
| `--edition=YEAR` | chooses the edition: 2015, 2018, 2021, or 2024, the default |
| `--crate-type=TYPE` | compiles a `bin`, `lib`, or `proc-macro` |
| `--test` | makes a program that runs the crate's tests |
| `--cfg=SPEC` | sets a condition for `#[cfg]` |
| `--extern=NAME=FILE` | compiles the crate in `FILE` along with this one |
| `--extern-edition=NAME=YEAR` | sets that crate's edition |
| `--extern-cfg=NAME=SPEC` | sets a condition for that crate |
| `--allow=LINT`, `--warn=LINT`, `--deny=LINT` | makes a lint silent, a warning, or an error |
| `--forbid=LINT` | like `--deny`, and attributes in the code can't change it |
| `--force-warn=LINT`, `--cap-lints=LEVEL` | overrides the others |
| `-Cpanic=unwind`, `-Cpanic=abort` | chooses what a panic does |
| `-Coverflow-checks=on` | makes arithmetic overflow panic |
| `-Cdebug-assertions=on` | keeps `debug_assert!` |

Unlike `rustc`, `--extern` takes a source file, since `v++` doesn't write `.rlib` files:

```sh
v++ --extern=dep=dep.rs main.rs -o main
```

`--help` also lists a few `-Z` options, which belong to tests of Rust's own library.
