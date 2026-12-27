/* __ehdr_start and __executable_start: the ELF header, in the image */
#include <elf.h>
#include <stdio.h>
#include <string.h>

extern const char __ehdr_start[], __executable_start[];

int main(void)
{
	const Elf64_Ehdr *header = (const Elf64_Ehdr *)__executable_start;

	printf("magic %d\n", !memcmp(header->e_ident, ELFMAG, SELFMAG));
	printf("same %d\n", __ehdr_start == __executable_start);
	printf("headers %d\n", header->e_phoff == sizeof *header);
	return 0;
}
