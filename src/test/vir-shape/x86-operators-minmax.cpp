// x86-operators (arch/x64/vir/operators.cpp): a choice by a strict float compare between the two
// values it compares is minps or maxps (vir::Op::Vbitsel and cmpps before).  `<=` gives the first
// of two equal values, 0.0 and -0.0, where minps gives the second: it stays, as does a choice of a
// value that was not compared.
// ROW: x86-operators
// TARGETS: x64
// STAGE: x86-operators
// COUNT: smaller: vbitsel : 0
// COUNT: smaller: = x86 : 1
// COUNT: larger: vbitsel : 0
// COUNT: larger: = x86 : 1
// COUNT: at_most: vbitsel : 1
// COUNT: other_value: vbitsel : 1
typedef float v4f __attribute__((vector_size(16)));
typedef int v4i __attribute__((vector_size(16)));

extern "C" v4f smaller(v4f a, v4f b)
{
    v4i c = a < b;
    return (v4f)(((v4i)a & c) | ((v4i)b & ~c));
}

extern "C" v4f larger(v4f a, v4f b)
{
    v4i c = a > b;
    return (v4f)(((v4i)a & c) | ((v4i)b & ~c));
}

extern "C" v4f at_most(v4f a, v4f b)
{
    v4i c = a <= b;
    return (v4f)(((v4i)a & c) | ((v4i)b & ~c));
}

extern "C" v4f other_value(v4f a, v4f b, v4f d)
{
    v4i c = a < b;
    return (v4f)(((v4i)a & c) | ((v4i)d & ~c));
}
