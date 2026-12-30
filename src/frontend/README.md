# frontend: from bytes to a typed AST

| Path | What |
|---|---|
| [lex/](lex/) | SIMD lexer; the keywords' identifier ids (`keywords.h`) |
| [pp/](pp/) | preprocessor, matching clang token for token |
| [cplusplus/](cplusplus/) | the C and C++ front end.  C is read in one pass, [cplusplus/c/](cplusplus/c/), which has the declaration cache too (`declaration-cache.cpp`) |
| [rust/](rust/) | Rust front end, a first subset ([doc/PLAN-rust.md](../../doc/PLAN-rust.md)) |
