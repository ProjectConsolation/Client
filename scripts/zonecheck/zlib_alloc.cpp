// The engine's zlib takes its memory from the engine. The offline tools have none, so they use the heap.
#include <cstdlib>

extern "C" void *Z_MallocInternal(size_t size)
{
    return calloc(1, size);
}

extern "C" void Z_FreeInternal(void *ptr)
{
    free(ptr);
}
