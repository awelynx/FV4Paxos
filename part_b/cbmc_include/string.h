#ifndef PART_B_CBMC_STRING_H
#define PART_B_CBMC_STRING_H

#include <stddef.h>

/* Declarations only. CBMC supplies the modeled C library bodies. */
size_t strlen(const char *text);
int memcmp(const void *left, const void *right, size_t size);
void *memcpy(void *destination, const void *source, size_t size);
void *memset(void *destination, int value, size_t size);

#endif
