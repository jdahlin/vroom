// __builtin_object_size of members, elements and offsets (types 0..3):
// the closest subobject, the whole variable, a pointer parameter's member.
struct inner { char fixed[3]; int end; char tail[2]; };
struct outer { int start; inner in[2]; char end[5]; };
struct one { int n; char a[1]; };

__attribute__((noinline)) int through(outer *p, one *o)
{
    if (__builtin_object_size(p->in[1].tail, 1) != 2)
        return 1;
    if (__builtin_object_size(p->in[1].tail + 1, 3) != 1)
        return 2;
    if (__builtin_object_size(p->in[1].tail, 0) != (__SIZE_TYPE__)-1)
        return 3;
    if (__builtin_object_size(p->in[1].tail, 2) != 0)
        return 4;
    if (__builtin_object_size(o->a, 1) != (__SIZE_TYPE__)-1)
        return 5;
    if (__builtin_object_size(o->a, 3) != 1)
        return 6;
    return 0;
}

int main()
{
    outer p;
    one o;
    if (__builtin_object_size(p.in[1].tail, 1) != 2)
        return 10;
    if (__builtin_object_size(p.in[1].tail, 0) != 12)
        return 11;
    if (__builtin_object_size(&p.in[1], 0) != 20)
        return 12;
    if (__builtin_object_size(&p, 0) != 36)
        return 13;
    return through(&p, &o);
}
