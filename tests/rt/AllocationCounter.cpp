#include "AllocationCounter.h"

#include <cassert>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace costalejana::test
{

struct CounterState
{
    bool counting = false;
    int allocations = 0;
    int deallocations = 0;
};

} // namespace costalejana::test

namespace
{

using costalejana::test::CounterState;

// One state per thread. A trivial type with constant initialisation needs no
// constructor call, so it is safe to touch from inside operator new.
CounterState& state() noexcept
{
    thread_local CounterState perThread;
    return perThread;
}

void* allocate(std::size_t size, std::size_t alignment)
{
    if (state().counting)
    {
        ++state().allocations;
    }
    // malloc(0) may return nullptr, which operator new must not.
    const auto bytes = size == 0 ? 1 : size;
    if (alignment <= alignof(std::max_align_t))
    {
        // A replacement operator new has to get memory from somewhere below
        // operator new itself (CLAUDE.md exception).
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
        return std::malloc(bytes);
    }
    // aligned_alloc needs a size that is a multiple of the alignment.
    const auto alignedBytes = (bytes + alignment - 1) / alignment * alignment;
    return std::aligned_alloc(alignment, alignedBytes);
}

void* allocateOrThrow(std::size_t size, std::size_t alignment)
{
    if (auto* memory = allocate(size, alignment))
    {
        return memory;
    }
    throw std::bad_alloc();
}

void release(void* memory) noexcept
{
    if (memory == nullptr)
    {
        return;
    }
    if (state().counting)
    {
        ++state().deallocations;
    }
    // Pairs with the malloc/aligned_alloc in allocate() (CLAUDE.md exception).
    // NOLINTNEXTLINE(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    std::free(memory);
}

constexpr std::size_t defaultAlignment = alignof(std::max_align_t);

} // namespace

namespace costalejana::test
{

ScopedAllocationCounter::ScopedAllocationCounter() noexcept : counterState(state())
{
    assert(!counterState.counting && "counters do not nest");
    counterState = {.counting = true, .allocations = 0, .deallocations = 0};
}

ScopedAllocationCounter::~ScopedAllocationCounter()
{
    counterState.counting = false;
}

int ScopedAllocationCounter::allocations() const noexcept
{
    return counterState.allocations;
}

int ScopedAllocationCounter::deallocations() const noexcept
{
    return counterState.deallocations;
}

} // namespace costalejana::test

// Every replaceable form is defined, so no allocation can bypass the counter
// whatever the standard library forwards to what.
//
// The standard library declares these with reserved parameter names (__sz,
// __p), which user code must not use, so the names can never match.
// NOLINTBEGIN(readability-inconsistent-declaration-parameter-name)

void* operator new(std::size_t size)
{
    return allocateOrThrow(size, defaultAlignment);
}

void* operator new[](std::size_t size)
{
    return allocateOrThrow(size, defaultAlignment);
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    return allocateOrThrow(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return allocateOrThrow(size, static_cast<std::size_t>(alignment));
}

void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    return allocate(size, defaultAlignment);
}

void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    return allocate(size, defaultAlignment);
}

void* operator new(std::size_t size, std::align_val_t alignment,
                   const std::nothrow_t& /*tag*/) noexcept
{
    return allocate(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment,
                     const std::nothrow_t& /*tag*/) noexcept
{
    return allocate(size, static_cast<std::size_t>(alignment));
}

void operator delete(void* memory) noexcept
{
    release(memory);
}

void operator delete[](void* memory) noexcept
{
    release(memory);
}

void operator delete(void* memory, std::size_t /*size*/) noexcept
{
    release(memory);
}

void operator delete[](void* memory, std::size_t /*size*/) noexcept
{
    release(memory);
}

void operator delete(void* memory, std::align_val_t /*alignment*/) noexcept
{
    release(memory);
}

void operator delete[](void* memory, std::align_val_t /*alignment*/) noexcept
{
    release(memory);
}

void operator delete(void* memory, std::size_t /*size*/, std::align_val_t /*alignment*/) noexcept
{
    release(memory);
}

void operator delete[](void* memory, std::size_t /*size*/, std::align_val_t /*alignment*/) noexcept
{
    release(memory);
}

void operator delete(void* memory, const std::nothrow_t& /*tag*/) noexcept
{
    release(memory);
}

void operator delete[](void* memory, const std::nothrow_t& /*tag*/) noexcept
{
    release(memory);
}

void operator delete(void* memory, std::align_val_t /*alignment*/,
                     const std::nothrow_t& /*tag*/) noexcept
{
    release(memory);
}

void operator delete[](void* memory, std::align_val_t /*alignment*/,
                       const std::nothrow_t& /*tag*/) noexcept
{
    release(memory);
}

// NOLINTEND(readability-inconsistent-declaration-parameter-name)
