enum { a, b, c=0 }; enum { d, e, f=e+2 };
static_assert(a==0&&b==1&&c==0&&d==0&&e==1&&f==3);
