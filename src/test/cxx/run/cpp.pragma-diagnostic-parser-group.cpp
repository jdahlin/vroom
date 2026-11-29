// A warning group that clang defines where a diagnostic of its parser uses
// it, not in DiagnosticGroups.td (V8's cxx-attribute-extension), is known to
// #pragma clang diagnostic ([cpp.pragma]): with unknown groups made errors
// this compiles.
#pragma clang diagnostic error "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wcxx-attribute-extension"
#pragma clang diagnostic ignored "-Wc++17-attribute-extensions"

int main()
{
    return 0;
}
