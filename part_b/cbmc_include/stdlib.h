#ifndef PART_B_CBMC_STDLIB_H
#define PART_B_CBMC_STDLIB_H

#include <stddef.h>

/* Declarations only. CBMC provides the modeled allocation and free bodies. */
void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *pointer, size_t size);
void free(void *pointer);

#endif
