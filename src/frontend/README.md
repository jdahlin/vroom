# frontend: from bytes to a typed AST

| Path | What |
|---|---|
| [lex/](lex/) | SIMD lexer; the keywords' identifier ids (`keywords.h`) |
| [pp/](pp/) | preprocessor, matching clang token for token |
| [c/](c/) | C parser and sema (in maintenance), and the declaration cache (`declaration-cache.cpp`) |
| [cplusplus/](cplusplus/) | C++ front end (the main focus) |
| [rust/](rust/) | Rust front end, a first subset ([doc/PLAN-rust.md](../../doc/PLAN-rust.md)) |
