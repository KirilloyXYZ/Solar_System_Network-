#ifndef TREEDICTIONARY_HPP
#define TREEDICTIONARY_HPP

#include <limits>
#include <stdexcept>

#include "IDictionary.hpp"
#include "../lab1/Sequence.hpp"
#include "../lab1/BinarySearchTree.hpp"

template<typename K, typename T,typename Compare=std::less<K>>
class TreeDictionary : public IDictionary<K, T>
{
private:
    BinarySearchTree<T, K, Compare> items;

public:
    explicit TreeDictionary(Compare compare={});

    std::size_t GetCount() const override;
    const T& Get(const K& key) const override;
    const T* Find(const K& key) const override;
    bool ContainsKey(const K& key) const override;
    void Add(K key, T value) override;
    void Set(K key, T value) override;
    void Remove(const K& key) override;
    bool TryRemove(const K& key) override;
    void Clear() override;
    void Load(const Sequence<std::pair<K, T>>& entries);
    bool IsValid() const;
    std::unique_ptr<IEnumerator<T, K>> GetEnumerator() const override;
    std::unique_ptr<IDictionary<K, T>> Clone() const;
    std::unique_ptr<IDictionary<K, T>> CreateEmpty() const;
};

template<typename K, typename T,typename Compare>
TreeDictionary<K, T, Compare>::TreeDictionary(Compare compare) : items(std::move(compare)) { }

template<typename K, typename T,typename Compare>
std::size_t TreeDictionary<K, T, Compare>::GetCount() const { return this->items.GetCount(); }


template<typename K, typename T,typename Compare>
const T& TreeDictionary<K, T, Compare>::Get(const K& key) const { return this->items.Get(key); }

template<typename K, typename T,typename Compare>
const T* TreeDictionary<K, T, Compare>::Find(const K& key) const { return this->items.Find(key); }

template<typename K, typename T,typename Compare>
bool TreeDictionary<K, T, Compare>::ContainsKey(const K& key) const { return this->items.Contains(key); }

template<typename K, typename T,typename Compare>
void TreeDictionary<K, T, Compare>::Add(K key, T value)
{
    if (!this->items.Insert(std::move_if_noexcept(key),std::move_if_noexcept(value))) { throw std::invalid_argument("TreeDictionary::Add: duplicate key"); }
}

template<typename K, typename T,typename Compare>
void TreeDictionary<K, T, Compare>::Set(K key, T value)
{
    if (ContainsKey(key)) this->items.Update(key,std::move_if_noexcept(value));
    else this->items.Insert(std::move_if_noexcept(key),std::move_if_noexcept(value));
}

template<typename K, typename T,typename Compare>
void TreeDictionary<K, T, Compare>::Remove(const K& key)
{
    if (!this->TryRemove(key)) { throw std::out_of_range("TreeDictionary::Remove: key not found"); }
}

template<typename K, typename T,typename Compare>
bool TreeDictionary<K, T, Compare>::TryRemove(const K& key) { return this->items.Remove(key); }

template<typename K, typename T,typename Compare>
void TreeDictionary<K, T, Compare>::Clear() { this->items.Clear(); }

template<typename K, typename T,typename Compare>
void TreeDictionary<K, T, Compare>::Load(const Sequence<std::pair<K, T>>& entries)
{
    TreeDictionary<K, T, Compare> result(this->items.Comparator());
    for (std::size_t i = 0; i < entries.GetLength(); ++i)
    {
        const auto& entry = entries.Get(i);
        if (i > 0 && !this->items.Comparator()(entries.Get(i - 1).first, entry.first))
        {
            throw std::invalid_argument("TreeDictionary::Load: keys must be strictly ordered");
        }
        result.Add(entry.first, entry.second);
    }
    this->items = std::move(result.items);
}

template<typename K, typename T,typename Compare>
bool TreeDictionary<K, T, Compare>::IsValid() const { return this->items.IsValid(); }

template<typename K, typename T,typename Compare>
std::unique_ptr<IEnumerator<T, K>> TreeDictionary<K, T, Compare>::GetEnumerator() const
{
    return this->items.GetEnumerator();
}

template<typename K, typename T,typename Compare>
std::unique_ptr<IDictionary<K, T>> TreeDictionary<K, T, Compare>::Clone() const
{
    return std::make_unique<TreeDictionary<K, T, Compare>>(*this);
}

template<typename K, typename T,typename Compare>
std::unique_ptr<IDictionary<K, T>> TreeDictionary<K, T, Compare>::CreateEmpty() const
{
    return std::make_unique<TreeDictionary<K, T, Compare>>(this->items.Comparator());
}

#endif
