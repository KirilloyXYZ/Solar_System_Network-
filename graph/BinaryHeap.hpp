#pragma once
#include "../lab1/ArraySequence.hpp"

#include <functional>

template<typename T,typename Compare=std::less<T>>
class BinaryHeap
{
private:
    ArraySequence<T> items;

    Compare before;
public:
    explicit BinaryHeap(Compare cmp={}):before(std::move(cmp)) {}
    bool IsEmpty() const { return !items.GetLength(); }
    const T& Top() const { return items.Get(0); }

    void Push(T value)
    {
        auto i = items.GetLength();
        items.Append(std::move(value));
        while (i && before(items.Get(i),items.Get((i-1)/2)))
        {
            std::swap(items.Get(i), items.Get((i - 1) / 2));
            i = (i - 1) / 2;
        }
    }

    T Pop()
    {
        T value = std::move(items.Get(0));
        auto size = items.GetLength() - 1;
        if (size) items.Get(0) = std::move(items.Get(size));
        items.RemoveAt(size);
        std::size_t i = 0;
        while (i < size / 2)
        {
            auto child = 2 * i + 1;
            if (child + 1 < size && before(items.Get(child+1),items.Get(child))) { ++child; }
            if (!before(items.Get(child),items.Get(i))) { break; }
            std::swap(items.Get(i), items.Get(child));
            i = child;
        }
        return value;
    }
};
