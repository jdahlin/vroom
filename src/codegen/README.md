# codegen: code generation

From the front end's AST to VIR and machine records. Shared state is in `codegen-internal.h`; the work queue in `unit-emit.cpp`.

| Path | What |
|---|---|
| [walk/](walk/) | the shared AST walker |
| [vir/](vir/) | the VIR builder, one pass per file |
| [rec/](rec/) | machine records and the per-CPU op table |
| [gen/](gen/) | generators |
| [opt/](opt/) | optimizations |
| [flow/](flow/) | control flow |

CPU-specific parts are in `../arch/<cpu>/codegen/`.
