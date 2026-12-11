#pragma once
#include "../lab1/ArraySequence.hpp"

template<typename T>
class BinaryHeap
{
private:
    ArraySequence<T> items;

public:
    bool IsEmpty() const { return !items.GetLength(); }
    const T& Top() const { return items.Get(0); }

    void Push(const T& value)
    {
        auto i = items.GetLength();
        items.Append(value);
        while (i && items.Get(i) < items.Get((i - 1) / 2))
        {
            std::swap(items.Get(i), items.Get((i - 1) / 2));
            i = (i - 1) / 2;
        }
    }

    T Pop()
    {
        T value = Top();
        auto size = items.GetLength() - 1;
        items.Get(0) = items.Get(size);
        items.RemoveAt(size);
        std::size_t i = 0;
        while (i < size / 2)
        {
            auto child = 2 * i + 1;
            if (child + 1 < size && items.Get(child + 1) < items.Get(child)) { ++child; }
            if (!(items.Get(child) < items.Get(i))) { break; }
            std::swap(items.Get(i), items.Get(child));
            i = child;
        }
        return value;
    }
};
