#pragma once

// Counts heap allocations and deallocations (SPEC 4.5): the test binary
// replaces the global operator new/delete, and every call is counted while a
// ScopedAllocationCounter is alive.
//
// Only calls on the thread that created the counter are counted, so other
// threads (test framework, JUCE) cannot add noise. If processBlock ever handed
// work to another thread, this counter would not see it; RealtimeSanitizer
// would not treat that thread as real-time either.
namespace costalejana::test
{

struct CounterState;

class ScopedAllocationCounter
{
public:
    ScopedAllocationCounter() noexcept;
    ~ScopedAllocationCounter();

    ScopedAllocationCounter(const ScopedAllocationCounter&) = delete;
    ScopedAllocationCounter& operator=(const ScopedAllocationCounter&) = delete;
    ScopedAllocationCounter(ScopedAllocationCounter&&) = delete;
    ScopedAllocationCounter& operator=(ScopedAllocationCounter&&) = delete;

    [[nodiscard]] int allocations() const noexcept;
    [[nodiscard]] int deallocations() const noexcept;

private:
    CounterState& counterState;
};

} // namespace costalejana::test
