/* The code of a program is as far from the beginning of its file as from that of its image: perf finds the unwind rules
   of an address by its offset in the file. */
#define _GNU_SOURCE
#include <link.h>
#include <stdio.h>
#include <string.h>

static int visit(struct dl_phdr_info *info, size_t size, void *data)
{
    int *checked = data;
    const ElfW(Phdr) *headers = 0;
    (void)size;
    if (*info->dlpi_name) /* (another module's: this program is first, and has no name) */
        return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        if (p->p_type != PT_LOAD)
            continue;
        if (!headers)
            headers = p;
        if (!(p->p_flags & PF_X))
            continue;
        if (p->p_offset != p->p_vaddr - headers->p_vaddr) {
            printf("code at %#lx is at offset %#lx\n", (long)p->p_vaddr, (long)p->p_offset);
            return 1;
        }
        ++*checked;
    }
    return 0;
}

int main(void)
{
    int checked = 0;
    if (dl_iterate_phdr(visit, &checked) || checked != 1)
        return 1;
    puts("code offsets are right");
    return 0;
}
