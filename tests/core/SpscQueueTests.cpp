#include "aidj/core/SpscQueue.h"

#include <catch2/catch_test_macros.hpp>

#include <thread>

using aidj::core::SpscQueue;

TEST_CASE ("SpscQueue preserves FIFO order", "[core][queue]")
{
    SpscQueue<int> q (8);
    REQUIRE (q.emptyApprox());

    for (int i = 0; i < 5; ++i)
        REQUIRE (q.push (i));

    REQUIRE (q.sizeApprox() == 5);

    for (int i = 0; i < 5; ++i)
    {
        auto v = q.pop();
        REQUIRE (v.has_value());
        REQUIRE (*v == i);
    }

    REQUIRE_FALSE (q.pop().has_value());
}

TEST_CASE ("SpscQueue rejects pushes when full and recovers", "[core][queue]")
{
    SpscQueue<int> q (4);
    const auto cap = q.maxSize();
    REQUIRE (cap >= 4);

    for (std::size_t i = 0; i < cap; ++i)
        REQUIRE (q.push (static_cast<int> (i)));

    REQUIRE_FALSE (q.push (999));
    REQUIRE (q.pop().value() == 0);
    REQUIRE (q.push (999));
}

TEST_CASE ("SpscQueue wraps around many times", "[core][queue]")
{
    SpscQueue<int> q (3);
    for (int i = 0; i < 1000; ++i)
    {
        REQUIRE (q.push (i));
        REQUIRE (q.pop().value() == i);
    }
}

TEST_CASE ("SpscQueue transfers 1M items between threads in order", "[core][queue][threads]")
{
    constexpr int count = 1'000'000;
    SpscQueue<int> q (256);

    std::thread producer ([&]
    {
        for (int i = 0; i < count;)
            if (q.push (i))
                ++i;
            else
                std::this_thread::yield();
    });

    int expected = 0;
    bool ordered = true;
    while (expected < count)
    {
        if (auto v = q.pop())
        {
            ordered = ordered && (*v == expected);
            ++expected;
        }
        else
        {
            std::this_thread::yield();
        }
    }

    producer.join();
    REQUIRE (ordered);
    REQUIRE (q.emptyApprox());
}
