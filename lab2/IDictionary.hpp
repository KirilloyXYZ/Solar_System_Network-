#ifndef IDICTIONARY_HPP
#define IDICTIONARY_HPP

#include <cstddef>
#include <memory>
#include <utility>


#include "../lab1/IEnumerator.hpp"

template<typename K, typename T>
class IDictionary
{
public:
    virtual ~IDictionary() = default;

    virtual std::size_t GetCount() const = 0;
    virtual const T& Get(const K& key) const = 0;
    virtual const T* Find(const K& key) const = 0;
    virtual bool ContainsKey(const K& key) const = 0;
    virtual void Add(K key, T value) = 0;
    virtual void Set(K key, T value) = 0;
    virtual void Remove(const K& key) = 0;
    virtual bool TryRemove(const K& key) = 0;
    virtual void Clear() = 0;
    virtual std::unique_ptr<IEnumerator<T, K>> GetEnumerator() const = 0;

};
#endif
