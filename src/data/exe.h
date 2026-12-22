/* Tables of the original game are read at run time from the user's HORDE.EXE (CD version):
   the port never ships them. The data object (linear 0x60000.., docs/ENGINE.md) and the
   code object (0x10000.., for small tables inside functions) are loaded, without fixups,
   so only plain data (no pointers) may be read. */
#ifndef HORDE_EXE_H
#define HORDE_EXE_H

#include <stdint.h>

#define EXE_DATA_BASE 0x60000u
#define EXE_CODE_BASE 0x10000u

int  exe_load(const char *path);     /* 0 = ok, -1 = file, -2 = not the CD HORDE.EXE */
void exe_free(void);
/* Pointer to linear address addr in the code or data object (NULL if out of range). */
const uint8_t *exe_data(uint32_t addr, uint32_t len);

#endif
