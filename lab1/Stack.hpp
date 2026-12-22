#pragma once
#include "DynamicArray.hpp"

template<class T>
class Stack
{
    DynamicArray<T> items;
public:
    Stack()=default;
    Stack(const Stack&)=delete;
    Stack& operator=(const Stack&)=delete;
    Stack(Stack&&) noexcept=default;
    Stack& operator=(Stack&&) noexcept=default;
    void Push(T value) { items.PushBack(std::move_if_noexcept(value)); }
    void Pop() { items.PopBack(); }
    bool IsEmpty() const { return !items.GetSize(); }
    T& Top() { return items.Get(items.GetSize()-1); }
    const T& Top() const { return items.Get(items.GetSize()-1); }
};
