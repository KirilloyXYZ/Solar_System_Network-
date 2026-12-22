#ifndef TREE_HPP
#define TREE_HPP

#include <cstddef>
#include <iosfwd>
#include <memory>

#include "IEnumerable.hpp"

template<typename T, typename K>
class Tree : public IEnumerable<T, K>
{
public:
    virtual ~Tree() = default;

    virtual bool Insert(K key, T value) = 0;
    virtual bool Remove(const K& key) = 0;
    virtual bool Contains(const K& key) const = 0;
    virtual const T& Get(const K& key) const = 0;

    virtual std::size_t GetCount() const = 0;
    virtual int GetHeight() const = 0;
    virtual const T& GetRoot() const = 0;
    virtual const K& GetRootKey() const = 0;
    virtual void Clear() = 0;
    virtual void Print(std::ostream& stream, void (*write)(std::ostream&, const K&, const T&),
                       std::size_t maxDepth = 8, std::size_t maxNodes = 100) const = 0;

};

#endif
