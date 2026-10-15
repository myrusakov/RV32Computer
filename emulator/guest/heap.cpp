#include <stddef.h>
#include <stdint.h>

#define HEAP_ALIGNMENT 16u

typedef struct HeapBlock
{
    uint32_t size;
    struct HeapBlock* previous;
    struct HeapBlock* next;
    struct HeapBlock* previousFree;
    struct HeapBlock* nextFree;
    uint32_t free;
    uint32_t reserved[2];
} HeapBlock;

extern "C"
{
    extern uint8_t __heap_start[];
    extern uint8_t __heap_end[];
}

static HeapBlock* firstBlock;
static HeapBlock* firstFreeBlock;

static uint32_t aligned_size(const size_t size)
{
    if (size > UINT32_MAX - (HEAP_ALIGNMENT - 1u))
    {
        return 0u;
    }
    return ((uint32_t)size + HEAP_ALIGNMENT - 1u) & ~(HEAP_ALIGNMENT - 1u);
}

static int multiply_sizes(const size_t left, const size_t right, size_t* const result)
{
    uint32_t multiplicand = (uint32_t)left;
    uint32_t multiplier = (uint32_t)right;
    uint32_t product = 0u;
    while (multiplier != 0u)
    {
        if ((multiplier & 1u) != 0u)
        {
            if (product > UINT32_MAX - multiplicand)
            {
                return 0;
            }
            product += multiplicand;
        }
        multiplier >>= 1u;
        if (multiplier != 0u)
        {
            if (multiplicand > UINT32_MAX - multiplicand)
            {
                return 0;
            }
            multiplicand += multiplicand;
        }
    }
    *result = product;
    return 1;
}

static void initialize_heap(void)
{
    if (firstBlock != 0)
    {
        return;
    }

    const uintptr_t heapStart = (uintptr_t)__heap_start;
    const uintptr_t heapEnd = (uintptr_t)__heap_end;
    if (heapEnd <= heapStart + sizeof(HeapBlock))
    {
        return;
    }

    firstBlock = (HeapBlock*)heapStart;
    firstBlock->size = (uint32_t)(heapEnd - heapStart - sizeof(HeapBlock));
    firstBlock->previous = 0;
    firstBlock->next = 0;
    firstBlock->previousFree = 0;
    firstBlock->nextFree = 0;
    firstBlock->free = 1u;
    firstBlock->reserved[0] = 0u;
    firstBlock->reserved[1] = 0u;
    firstFreeBlock = firstBlock;
}

static void remove_free_block(HeapBlock* const block)
{
    if (block->previousFree != 0)
    {
        block->previousFree->nextFree = block->nextFree;
    }
    else
    {
        firstFreeBlock = block->nextFree;
    }

    if (block->nextFree != 0)
    {
        block->nextFree->previousFree = block->previousFree;
    }

    block->previousFree = 0;
    block->nextFree = 0;
}

static void insert_free_block(HeapBlock* const block)
{
    block->previousFree = 0;
    block->nextFree = firstFreeBlock;
    if (firstFreeBlock != 0)
    {
        firstFreeBlock->previousFree = block;
    }
    firstFreeBlock = block;
}

extern "C" void* malloc(const size_t requestedSize)
{
    initialize_heap();
    const uint32_t size = aligned_size(requestedSize == 0u ? 1u : requestedSize);
    if (firstBlock == 0 || size == 0u)
    {
        return 0;
    }

    HeapBlock* block = firstFreeBlock;
    while (block != 0)
    {
        if (block->size >= size)
        {
            remove_free_block(block);

            const uint32_t remainder = block->size - size;
            if (remainder >= sizeof(HeapBlock) + HEAP_ALIGNMENT)
            {
                HeapBlock* next = (HeapBlock*)((uint8_t*)(block + 1) + size);
                next->size = remainder - (uint32_t)sizeof(HeapBlock);
                next->previous = block;
                next->next = block->next;
                if (next->next != 0)
                {
                    next->next->previous = next;
                }
                next->previousFree = 0;
                next->nextFree = 0;
                next->free = 1u;
                next->reserved[0] = 0u;
                next->reserved[1] = 0u;
                block->size = size;
                block->next = next;
                insert_free_block(next);
            }
            block->free = 0u;
            return block + 1;
        }
        block = block->nextFree;
    }

    return 0;
}

extern "C" uint32_t rv32_heap_free_bytes(void)
{
    initialize_heap();
    uint32_t total = 0u;
    for (HeapBlock* block = firstBlock; block != 0; block = block->next)
    {
        if (block->free != 0u)
        {
            total += block->size;
        }
    }
    return total;
}

extern "C" uint32_t rv32_heap_largest_free_block(void)
{
    initialize_heap();
    uint32_t largest = 0u;
    for (HeapBlock* block = firstBlock; block != 0; block = block->next)
    {
        if (block->free != 0u && block->size > largest)
        {
            largest = block->size;
        }
    }
    return largest;
}

extern "C" void free(void* const pointer)
{
    if (pointer == 0)
    {
        return;
    }

    HeapBlock* const block = (HeapBlock*)pointer - 1;
    if (block->free != 0u)
    {
        return;
    }

    HeapBlock* merged = block;
    if (merged->previous != 0 && merged->previous->free != 0u)
    {
        HeapBlock* const previous = merged->previous;
        remove_free_block(previous);
        previous->size += (uint32_t)sizeof(HeapBlock) + merged->size;
        previous->next = merged->next;
        if (previous->next != 0)
        {
            previous->next->previous = previous;
        }
        merged = previous;
    }

    if (merged->next != 0 && merged->next->free != 0u)
    {
        HeapBlock* const next = merged->next;
        remove_free_block(next);
        merged->size += (uint32_t)sizeof(HeapBlock) + next->size;
        merged->next = next->next;
        if (merged->next != 0)
        {
            merged->next->previous = merged;
        }
    }

    merged->free = 1u;
    insert_free_block(merged);
}

extern "C" void* calloc(const size_t count, const size_t size)
{
    size_t totalSize = 0u;
    if (!multiply_sizes(count, size, &totalSize))
    {
        return 0;
    }

    uint8_t* const pointer = (uint8_t*)malloc(totalSize);
    if (pointer == 0)
    {
        return 0;
    }
    for (size_t i = 0u; i < totalSize; ++i)
    {
        pointer[i] = 0u;
    }
    return pointer;
}

extern "C" void* realloc(void* const pointer, const size_t size)
{
    if (pointer == 0)
    {
        return malloc(size);
    }
    if (size == 0u)
    {
        free(pointer);
        return 0;
    }

    HeapBlock* const oldBlock = (HeapBlock*)pointer - 1;
    if (oldBlock->size >= size)
    {
        return pointer;
    }

    uint8_t* const replacement = (uint8_t*)malloc(size);
    if (replacement == 0)
    {
        return 0;
    }
    const uint8_t* const source = (const uint8_t*)pointer;
    for (uint32_t i = 0u; i < oldBlock->size; ++i)
    {
        replacement[i] = source[i];
    }
    free(pointer);
    return replacement;
}

struct _reent;

// Newlib calls the reentrant allocation entry points internally (for example,
// when fopen allocates a FILE object). Route them through the same allocator as
// C++ so that two allocators cannot claim overlapping parts of the guest heap.
extern "C" void* _malloc_r(struct _reent*, const size_t size)
{
    return malloc(size);
}

extern "C" void _free_r(struct _reent*, void* const pointer)
{
    free(pointer);
}

extern "C" void* _calloc_r(struct _reent*, const size_t count, const size_t size)
{
    return calloc(count, size);
}

extern "C" void* _realloc_r(struct _reent*, void* const pointer, const size_t size)
{
    return realloc(pointer, size);
}

extern "C" void* memcpy(void* const destination, const void* const source, const size_t size)
{
    uint8_t* const output = (uint8_t*)destination;
    const uint8_t* const input = (const uint8_t*)source;
    for (size_t i = 0u; i < size; ++i)
    {
        output[i] = input[i];
    }
    return destination;
}

extern "C" void* memmove(void* const destination, const void* const source, const size_t size)
{
    uint8_t* const output = (uint8_t*)destination;
    const uint8_t* const input = (const uint8_t*)source;
    const uintptr_t outputAddress = (uintptr_t)output;
    const uintptr_t inputAddress = (uintptr_t)input;
    if (outputAddress < inputAddress)
    {
        for (size_t i = 0u; i < size; ++i)
        {
            output[i] = input[i];
        }
    }
    else if (outputAddress > inputAddress)
    {
        for (size_t i = size; i != 0u; --i)
        {
            output[i - 1u] = input[i - 1u];
        }
    }
    return destination;
}

extern "C" void* memset(void* const destination, const int value, const size_t size)
{
    uint8_t* const output = (uint8_t*)destination;
    for (size_t i = 0u; i < size; ++i)
    {
        output[i] = (uint8_t)value;
    }
    return destination;
}
