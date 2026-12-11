/* The VCC_TRACK_DIAG debug aid: where in vcc each diagnostic was reported. */
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include <ctype.h>
#include "port/module.h"
#include <errno.h>

namespace pp
{

/* " {vcc file.c:123 function}": where vcc reported it (VCC_TRACK_DIAG; symbolized by atos) */
VPRIV void diag_report_site_text(common::Buffer *b, const void *pc)
{
    port::ModuleOfAddress di{};
    char cmd[1200], out[512];
    FILE *f = nullptr;
    const char *l, *r;

    common::buffer_string_append(b, " {vcc ");
    if (!pc || !port::module_of_address(pc, &di) || strlen(di.path) > 1024 ||
        strchr(di.path, '\'')) {
        common::buffer_string_append(b, "?}");
        return;
    }
    snprintf(cmd, sizeof(cmd), "atos -o '%s' -l %p %p 2>/dev/null", di.path,
             di.base, static_cast<const char *>(pc) - 1);
    /* "function (in vpp) (expr.c:123)" with debug info, else "function (in vpp) + 6304" */
    if ((f = popen(cmd, "r")) && fgets(out, sizeof(out), f) &&
        (l = strstr(out, " (in "))) {
        common::buffer_append(b, out, static_cast<size_t>(l - out));
        if ((l = strrchr(out, '(')) && (r = strchr(l, ')')) &&
            memchr(l, ':', static_cast<size_t>(r - l))) {
            common::buffer_string_append(b, " ");
            common::buffer_append(b, l + 1, static_cast<size_t>(r - l - 1));
        } else if ((l = strstr(out, ") + "))) {
            common::buffer_string_append(b, "+");
            common::buffer_append(b, l + 4, strcspn(l + 4, "\n"));
        }
    } else {
        const char *base = strrchr(di.path, '/');

        const char *selected;
        if (base) {
            selected = base + 1;
        } else {
            selected = di.path;
        }
        common::buffer_format_append(
            b, "%s+%#lx", selected,
            static_cast<unsigned long>(static_cast<const char *>(pc) -
                                       static_cast<const char *>(di.base)));
    }
    if (f)
        pclose(f);
    common::buffer_string_append(b, "}");
}

} // namespace pp
