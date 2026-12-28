# vroom: the toolchain as a library

Compile, link and archive by typed requests instead of command lines.  New code
beside `driver/`, which it will replace: the interface is whole, most of what is
behind it is a stub that answers `Status::Unimplemented`.  No tool uses it yet.

```
command/            words -> Invocation, diagnostics -> text
   |
vroom/   Session::prepare (toolchain_find, plan_make) -> compile, link, archive
   |                                    (or an Executor: many, isolated)
frontend/ codegen/ as/ ld/
```

| Header (`include/vroom/`) | Purpose | Boundary | State |
|---|---|---|---|
| `invocation.h` | one command, understood | no argv, no spelling of an option | types |
| `options.h` | the vocabulary of a compile | says what is wanted, not who asked | defaults of code generation written |
| `inspection.h` | what vroom's own developers ask a compile to show | nothing a user needs | written, read by nothing yet |
| `link.h` | the vocabulary of a link | one ordered input list | types |
| `files.h` | the only way to read a file | knows no include path | given files written, the disk is a stub |
| `toolchain.h` | finds headers, startup files, libraries | the only place that looks; reads no environment | stub |
| `plan.h` | cuts an invocation into jobs | decides, does nothing | written |
| `session.h` | runs jobs, holds what they share | nothing in it changes a result | `run` written, jobs are stubs |
| `staged-link.h` | a link that is given its objects as they are compiled | their order changes nothing | the interface and its checks; the work is still in `finish` |
| `stop.h` | asks running work to end | an argument of a call, never in a job | written |
| `executor.h` | many compiles, in this process or in workers | knows no graph or priority | stub |
| `prefix.h` | headers analysed once for many units | shows in nothing but time | stub |
| `result.h` | what a job gives back | facts; what to do is the caller's | types |
| `diagnostic.h` | messages as records | no stream, no style | written |
| `serialize.h` | a job as bytes, and its cache and prefix keys | the request, not its files' contents | reading is a stub |
| `storage.h` | the memory behind a returned value | not a job's working memory | written |

`job-fields.h` (here) names every field of a compile job and what follows from it;
a new field that is not in it does not compile.

Rules:

- Nothing here includes `command/` or `driver/` (`vtest --check layering`).
- No `getenv`, no `getcwd`, no clock, no stream, no `exit`: input comes in the request, output goes out
  in the result.
- Raw choices and made choices are different types (`CodegenRequest`,
  `CodegenOptions`); one function goes between them.
- A stub calls `unimplemented()`, so `grep -rn unimplemented src/vroom src/command`
  is the list of what is left.
- Each part is replaced on its own, compared with what `driver/` does for the same
  command, and reviewed.

## Who keeps what alive

A job points into its invocation, toolchain and plan.  A `PreparedCommand` holds the three; who
has a scheduler keeps it until its jobs are done, and nothing else.  A result owns all it has.

## Open, before the old driver goes

- Which defaults are the language's or the target's, and which are clang's manners: the resolvers
  have clang 23's for all.  An MSVC front end can say its own in the request.
- Resolved language options have the type of the unresolved ones; only code generation has two.
- Writing a depfile from a cached result: `FileRead` does not say which files are system headers,
  which `-MMD` leaves out.
- `ToolchainRequest` has what to find and what to link in one; only the first should decide
  whether two commands share a found toolchain.
- `Files::read` and the planner's check of output names search lists; to be measured when a build
  keeps many files in memory.
