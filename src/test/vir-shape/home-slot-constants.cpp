// A call that may throw stores its live cleanups' operands to home slots
// (Emitter::store_home), but not an operand that is a constant: a slot or a
// symbol address is rebuilt in the landing pad.  FunctionBuilder::is_constant
// tested constant_count, which is 0 until canon, so every address was stored.
// ROW: none
// TARGETS: x64 a64
// FLAGS: -fvir-cxx=only -fexceptions
// COUNT: _Z3useb: call @_ZN5GuardD1Ev %s2 \(\$0:ptr\): 2
struct Guard {
    ~Guard();
    int v;
};
void may_throw();
void use(bool)
{
    Guard g;
    may_throw();
}
