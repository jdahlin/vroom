struct Holder {
    _Complex float z;
    int n;
};

_Complex double twice(_Complex double z);
_Complex float swap_parts(int a, _Complex float z, _Complex float w);
Holder held(Holder h, double a, double b, double c, double d, double e,
            double f, double g, _Complex double z);
