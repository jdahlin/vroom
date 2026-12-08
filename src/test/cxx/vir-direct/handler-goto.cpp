// [ext:gnu_labels_as_values] goto *&&label does not leave a handler
// (bench/vcc-vir-x86.py).
void leaves()
{
    try {
    } catch (...) {
        goto *&&out;
    }
out:;
}
