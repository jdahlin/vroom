// [expr.delete]/2, [expr.const]/5.18: deleting a pointer one past the end
// of a heap-allocated object is not a constant expression.
static_assert((delete (new int + 1), true)); /*% error */
