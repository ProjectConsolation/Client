#pragma once

// The memory of the physics engine: a heap that only grows until it is reset, lists that keep freed items,
// and lookup tables. Everything comes from one block that Phys_Init allocates.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <unordered_map>

namespace qos
{

class phys_memory_heap
{
public:
    void set_buffer(void *buffer, size_t size)
    {
        m_start = (uint8_t *)buffer;
        m_end = m_start + size;
        m_cur = m_start;
    }
    void *allocate(size_t size, size_t align = 16)
    {
        const uintptr_t cur = ((uintptr_t)m_cur + align - 1) & ~(uintptr_t)(align - 1);
        if (!m_start || cur + size > (uintptr_t)m_end)
            return nullptr;
        m_cur = (uint8_t *)(cur + size);
        return (void *)cur;
    }
    template <typename T>
    T *allocate(int count = 1)
    {
        T *items = (T *)allocate(sizeof(T) * (size_t)count, alignof(T) > 16 ? alignof(T) : 16);
        for (int i = 0; items && i < count; ++i)
            new (&items[i]) T();
        return items;
    }
    // Takes the rest of the heap for writing; commit says how much was used.
    template <typename T>
    T *begin_open(int *capacity)
    {
        const uintptr_t cur = ((uintptr_t)m_cur + 15) & ~(uintptr_t)15;
        m_cur = (uint8_t *)(cur < (uintptr_t)m_end ? cur : (uintptr_t)m_end);
        *capacity = (int)((size_t)(m_end - m_cur) / sizeof(T));
        return (T *)m_cur;
    }
    template <typename T>
    void commit_open(int count)
    {
        m_cur += sizeof(T) * (size_t)count;
    }
    uint8_t *mark() const { return m_cur; }
    void release(uint8_t *mark) { m_cur = mark; }
    void reset() { m_cur = m_start; }
    size_t used() const { return (size_t)(m_cur - m_start); }

private:
    uint8_t *m_start = nullptr;
    uint8_t *m_end = nullptr;
    uint8_t *m_cur = nullptr;
};

// Items in use are a list with the newest first. A pool may outgrow its planned count while the heap has room.
// T needs m_prev_T_internal and m_next_T_internal.
template <typename T>
class phys_free_list
{
public:
    phys_memory_heap *m_heap = nullptr;
    T *m_first = nullptr;
    int m_count = 0;

    T *add()
    {
        T *item = m_free;
        if (item)
            m_free = item->m_next_T_internal;
        else
        {
            item = (T *)m_heap->allocate(sizeof(T));
            if (!item)
                return nullptr;
        }
        new (item) T();
        item->m_prev_T_internal = nullptr;
        item->m_next_T_internal = m_first;
        if (m_first)
            m_first->m_prev_T_internal = item;
        m_first = item;
        ++m_count;
        return item;
    }
    void remove(T *item)
    {
        if (!item)
            return;
        --m_count;
        if (item->m_prev_T_internal)
            item->m_prev_T_internal->m_next_T_internal = item->m_next_T_internal;
        else
            m_first = item->m_next_T_internal;
        if (item->m_next_T_internal)
            item->m_next_T_internal->m_prev_T_internal = item->m_prev_T_internal;
        item->m_next_T_internal = m_free;
        m_free = item;
    }
    void remove_all()
    {
        while (m_first)
            remove(m_first);
    }
    // For a new heap: forgets everything.
    void init(phys_memory_heap *heap)
    {
        m_heap = heap;
        m_first = nullptr;
        m_free = nullptr;
        m_count = 0;
    }

private:
    T *m_free = nullptr;
};

template <typename T>
struct phys_free_list_node
{
    T *m_prev_T_internal = nullptr;
    T *m_next_T_internal = nullptr;
};

struct phys_pair_key
{
    uintptr_t a = 0;
    uintptr_t b = 0;
    bool operator==(const phys_pair_key &) const = default;
};
struct phys_pair_key_hash
{
    size_t operator()(const phys_pair_key &k) const { return (size_t)((k.a * 0x9E3779B97F4A7C15ull) ^ (k.b + (k.a >> 7))); }
};

// SUQOS: DEVIATION - the DLL has AVL trees inside the items. They are only ever searched, never walked,
// so a hash table gives the same results.
template <typename T>
using phys_pair_table = std::unordered_map<phys_pair_key, T *, phys_pair_key_hash>;
template <typename T>
using phys_table = std::unordered_map<const void *, T *>;

} // namespace qos
