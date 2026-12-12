/* a system header (found through -isystem): no diagnostic, though
   -Werror=zero-length-array promotes the extension's warning to an error */
int in_system_header[0];
struct InSystemHeader {
    int a[0];
};
