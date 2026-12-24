/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* every attribute whose arguments the parser passes over is reported
   (doc/PLAN-sema2-recovery.md) */
[[clang::unsafe_buffer_usage(1)]] int first();
[[clang::unsafe_buffer_usage(2)]] int second();
