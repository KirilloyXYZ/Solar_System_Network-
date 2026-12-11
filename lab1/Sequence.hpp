#ifndef SEQUENCE_HPP
#define SEQUENCE_HPP

#include <cstddef>

template<typename T>
class Sequence
{
public:
    virtual ~Sequence() = default;

    virtual const T& Get(std::size_t index) const = 0;
    virtual std::size_t GetLength() const = 0;
    virtual void Append(const T& value) = 0;
    virtual void RemoveAt(std::size_t index) = 0;
};

// Слоты доступны за O(1). Для указателей удаление хвоста не выделяет память.
template<typename T>
class IndexedSequence : public Sequence<T>
{
public:
    using Sequence<T>::Get;
    virtual T& Get(std::size_t index) = 0;
};

#endif
