#pragma once
// Lock-free, wait-free, single-producer / single-consumer ring buffer.
//
// Used to pass commands from the message (UI / AI) thread to the real-time audio
// thread and to hand retired objects back. All storage is allocated once in the
// constructor; push() and pop() never allocate, lock or block, so they are safe to
// call from an audio callback.

#include <atomic>
#include <cstddef>
#include <optional>
#include <type_traits>
#include <vector>

namespace aidj::core
{

#if defined(_MSC_VER)
 #pragma warning(push)
 #pragma warning(disable : 4324)   // padding from alignas is intentional (avoids false sharing)
#endif

template <typename T>
class SpscQueue
{
    static_assert (std::is_nothrow_move_assignable_v<T>, "T must be nothrow move-assignable");
    static_assert (std::is_default_constructible_v<T>, "T must be default constructible");

public:
    /** Creates a queue able to hold at least `minCapacity` elements. */
    explicit SpscQueue (std::size_t minCapacity)
        : capacity (roundUpToPowerOfTwo (minCapacity + 1)),
          mask (capacity - 1),
          slots (capacity)
    {
    }

    SpscQueue (const SpscQueue&) = delete;
    SpscQueue& operator= (const SpscQueue&) = delete;

    /** Producer thread only. Returns false (and leaves `value` untouched) if full. */
    [[nodiscard]] bool push (T&& value) noexcept
    {
        const auto w = writeIndex.load (std::memory_order_relaxed);
        const auto next = (w + 1) & mask;

        if (next == readIndex.load (std::memory_order_acquire))
            return false;

        slots[w] = std::move (value);
        writeIndex.store (next, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool push (const T& value) noexcept (std::is_nothrow_copy_constructible_v<T>)
    {
        T copy (value);
        return push (std::move (copy));
    }

    /** Consumer thread only. */
    [[nodiscard]] std::optional<T> pop() noexcept
    {
        const auto r = readIndex.load (std::memory_order_relaxed);

        if (r == writeIndex.load (std::memory_order_acquire))
            return std::nullopt;

        std::optional<T> result (std::move (slots[r]));
        writeBackDefault (slots[r]);
        readIndex.store ((r + 1) & mask, std::memory_order_release);
        return result;
    }

    /** Approximate; exact only when called from the producer or consumer while the other is idle. */
    [[nodiscard]] std::size_t sizeApprox() const noexcept
    {
        const auto w = writeIndex.load (std::memory_order_acquire);
        const auto r = readIndex.load (std::memory_order_acquire);
        return (w - r) & mask;
    }

    [[nodiscard]] bool emptyApprox() const noexcept { return sizeApprox() == 0; }

    /** Maximum number of elements the queue can hold at once. */
    [[nodiscard]] std::size_t maxSize() const noexcept { return capacity - 1; }

private:
    static void writeBackDefault (T& slot) noexcept { slot = T {}; }

    static std::size_t roundUpToPowerOfTwo (std::size_t v) noexcept
    {
        std::size_t p = 2;
        while (p < v)
            p <<= 1;
        return p;
    }

    const std::size_t capacity;
    const std::size_t mask;
    std::vector<T> slots;

    // Keep producer and consumer indices on separate cache lines to avoid false sharing.
    alignas (64) std::atomic<std::size_t> writeIndex { 0 };
    alignas (64) std::atomic<std::size_t> readIndex { 0 };
};

#if defined(_MSC_VER)
 #pragma warning(pop)
#endif

} // namespace aidj::core
