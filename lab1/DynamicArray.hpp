#pragma once
#include <algorithm>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

template<class T>
class ArrayStorage
{
protected:
    std::unique_ptr<T[]> items;
    std::size_t size=0, capacity=0;
    static constexpr auto MaxSize=std::numeric_limits<std::size_t>::max()/sizeof(T);
    static constexpr bool Move=std::is_nothrow_move_assignable_v<T> || !std::is_copy_assignable_v<T>;
    static constexpr bool Safe=Move ? std::is_nothrow_move_assignable_v<T> : std::is_nothrow_copy_assignable_v<T>;

    static void Transfer(T& to,T& from)
    {
        if constexpr (Move) to=std::move(from);
        else to=from;
    }
    std::size_t NextCapacity() const
    {
        if (size==MaxSize) throw std::length_error("DynamicArray is full");
        return capacity ? (capacity>MaxSize/2 ? MaxSize : capacity*2) : 1;
    }
public:
    ArrayStorage()=default;
    ArrayStorage(ArrayStorage&& other) noexcept { *this=std::move(other); }
    ArrayStorage& operator=(ArrayStorage&& other) noexcept
    {
        if (this!=&other)
        {
            items=std::move(other.items);
            size=std::exchange(other.size,0);
            capacity=std::exchange(other.capacity,0);
        }
        return *this;
    }
    void Reserve(std::size_t n)
    {
        if (n<=capacity) return;
        if (n>MaxSize) throw std::length_error("DynamicArray capacity overflow");
        std::unique_ptr<T[]> buffer(new T[n]);
        for (std::size_t i=0;i<size;++i) Transfer(buffer[i],items[i]);
        items=std::move(buffer);
        capacity=n;
    }
    // Stage the argument before modifying aliased storage. A throwing move-only
    // assignment can leave moved-from elements, but storage and size stay valid.
    void PushBack(T value) { Insert(size,value); }
    void InsertAt(std::size_t index,T value) { Insert(index,value); }
private:
    void Insert(std::size_t index,T& value)
    {
        if (index>size) throw std::out_of_range("DynamicArray insert");
        if (size==capacity || (index<size && !Safe && std::is_copy_assignable_v<T>))
        {
            auto n=size==capacity ? NextCapacity() : capacity;
            std::unique_ptr<T[]> buffer(new T[n]);
            Transfer(buffer[index],value);
            for (std::size_t i=0;i<size;++i) Transfer(buffer[i+(i>=index)],items[i]);
            items=std::move(buffer);
            capacity=n;
        }
        else
        {
            for (auto i=size;i>index;--i) Transfer(items[i],items[i-1]);
            Transfer(items[index],value);
        }
        ++size;
    }
public:
    void PopBack()
    {
        if (!size) throw std::out_of_range("DynamicArray pop");
        T empty{};
        Transfer(items[size-1],empty);
        --size;
    }
    void RemoveAt(std::size_t index)
    {
        if (index>=size) throw std::out_of_range("DynamicArray remove");
        if (index+1==size) { PopBack(); return; }
        if constexpr (!Safe && std::is_copy_assignable_v<T>)
        {
            std::unique_ptr<T[]> buffer(new T[capacity]);
            for (std::size_t i=0;i<size-1;++i) buffer[i]=items[i+(i>=index)];
            items=std::move(buffer);
        }
        else
        {
            T empty{};
            for (auto i=index;i+1<size;++i) Transfer(items[i],items[i+1]);
            Transfer(items[size-1],empty);
        }
        --size;
    }
    void Clear() noexcept { items.reset(); capacity=size=0; }
    std::size_t GetSize() const { return size; }
    std::size_t GetCapacity() const { return capacity; }
    const T& Get(std::size_t i) const
    {
        if (i>=size) throw std::out_of_range("DynamicArray index");
        return items[i];
    }
    T& Get(std::size_t i)
    {
        if (i>=size) throw std::out_of_range("DynamicArray index");
        return items[i];
    }
    T* begin() { return items.get(); }
    T* end() { return size ? begin()+size : begin(); }
    const T* begin() const { return items.get(); }
    const T* end() const { return size ? begin()+size : begin(); }
};

template<class T,bool Copy=std::is_copy_assignable_v<T>>
class DynamicArray : public ArrayStorage<T> {};

template<class T>
class DynamicArray<T,true> : public ArrayStorage<T>
{
public:
    DynamicArray()=default;
    DynamicArray(const T* src,std::size_t n)
    {
        if (!src && n) throw std::invalid_argument("Null array");
        this->Reserve(n);
        for (std::size_t i=0;i<n;++i) this->items[i]=src[i];
        this->size=n;
    }
    DynamicArray(const DynamicArray& other):DynamicArray(other.begin(),other.size) {}
    DynamicArray& operator=(const DynamicArray& other)
    {
        if (this!=&other) *this=DynamicArray(other);
        return *this;
    }
    DynamicArray(DynamicArray&&) noexcept=default;
    DynamicArray& operator=(DynamicArray&&) noexcept=default;
};
