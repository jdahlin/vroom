#pragma once
asm(".globl from_first\nfrom_first = 1");
namespace assembled
{
asm(".globl from_namespace\nfrom_namespace = 2");
}
extern "C" {
asm(".globl from_linkage\nfrom_linkage = 3");
}
