/* [impl.clang] a member that a local class of a template does not have is an error where the template is instantiated
   only: libc++'s __get_array_cookie names one for an ABI it does not know */
template <class T> int unknown(T)
{
    struct Local {
        int count;
    };
    Local local{};
    return local.other;
}

template <class T> int known(T value)
{
    struct Local {
        T count;
    };
    Local local{.count = value};
    return local.count;
}

int main()
{
    return known(3) - 3;
}
