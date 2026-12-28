// The two of Kern's secure_mem.h that these files use.
#pragma once
#include <stdlib.h>
#include <string.h>

static inline void secure_memzero(void *p, size_t n) {
  if (!p)
    return;
  memset(p, 0, n);
  __asm__ volatile("" : : "r"(p) : "memory");
}

#define SECURE_FREE_BUFFER(p, n)                                               \
  do {                                                                         \
    secure_memzero(p, n);                                                      \
    free(p);                                                                   \
    p = NULL;                                                                  \
  } while (0)
