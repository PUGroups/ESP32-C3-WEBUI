#pragma once
#include <cstdlib>
#define MALLOC_CAP_EXEC 1
#define MALLOC_CAP_INTERNAL 2
inline size_t heap_caps_get_free_size(int){return 0;}inline void*heap_caps_aligned_alloc(size_t,size_t,int){return nullptr;}inline void heap_caps_free(void*p){free(p);}
