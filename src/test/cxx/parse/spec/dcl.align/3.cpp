// [dcl.align] Example 3 (paragraph 7), work/spec/cxx-spec/dcl/dcl.align.md
// needs: P3
// status: annotated

alignas(T) alignas(A) T buffer[N];
