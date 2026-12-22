#ifndef BINARYSEARCHTREE_HPP
#define BINARYSEARCHTREE_HPP

#include <algorithm>
#include <cstddef>
#include <memory>
#include <functional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include "Tree.hpp"
#include "Stack.hpp"
#include "Comparison.hpp"

template<typename T, typename K, typename Compare=std::less<K>>
class BinarySearchTree : public Tree<T, K>
{
private:
    class Node
    {
    public:
        K key;
        T data;
        std::unique_ptr<Node> left;
        std::unique_ptr<Node> right;
        int height;

        template<class KeyArg,class ValueArg>
        Node(KeyArg&& key,ValueArg&& value) : key(std::forward<KeyArg>(key)), data(std::forward<ValueArg>(value)), height(1) { }
    };

    Compare compare;
    std::unique_ptr<Node> root;
    std::size_t count;
    std::size_t version;

    const Node* FindNode(const K& key) const;
    std::unique_ptr<Node> CloneNode(const Node* node, std::size_t& nodeCount) const;
    bool EqualNodes(const Node* left, const Node* right, bool (*equal)(const T&, const T&)) const;

    int NodeHeight(const Node* node) const;
    void UpdateHeight(Node* node);
    int GetBalance(const Node* node) const;
    void RotateLeft(std::unique_ptr<Node>& node);
    void RotateRight(std::unique_ptr<Node>& node);
    void Balance(std::unique_ptr<Node>& node);
    bool InsertNode(std::unique_ptr<Node>& node, K& key, T& value);
    bool RemoveNode(std::unique_ptr<Node>& node, const K& key);
    std::unique_ptr<Node> DetachMin(std::unique_ptr<Node>& node);
    int CheckNode(const Node* node, const K* lower, const K* upper, std::size_t& nodeCount) const;

    class Enumerator : public IEnumerator<T, K>
    {
    private:
        class Frame
        {
        public:
            const Node* node;
            std::size_t nextStep;

            explicit Frame(const Node* node=nullptr) : node(node), nextStep(0) { }
        };

        Stack<Frame> frames;
        const Node* current;
        std::string steps;
        const BinarySearchTree<T, K, Compare>& tree;
        std::size_t expectedVersion;

        void CheckVersion() const;
        void CheckCurrent() const;

    public:
        explicit Enumerator(const BinarySearchTree<T, K, Compare>& tree, TraversalOrder order = TraversalOrder::LKP);

        bool MoveNext() override;
        const T& GetCurrent() const override;
        const K& GetCurrentKey() const override;
    };

public:
    explicit BinarySearchTree(Compare compare={});
    BinarySearchTree(const BinarySearchTree<T, K, Compare>& other);
    BinarySearchTree(BinarySearchTree<T, K, Compare>&& other) noexcept(std::is_nothrow_move_constructible_v<Compare>);
    BinarySearchTree<T, K, Compare>& operator=(const BinarySearchTree<T, K, Compare>& other);
    BinarySearchTree<T, K, Compare>& operator=(BinarySearchTree<T, K, Compare>&& other) noexcept(std::is_nothrow_move_assignable_v<Compare>);
    ~BinarySearchTree() override = default;

    bool Insert(K key, T value) override;
    bool Update(const K& key, T value);
    bool Remove(const K& key) override;
    bool Contains(const K& key) const override;
    const T& Get(const K& key) const override;
    const T* Find(const K& key) const;
    const T& operator[](const K& key) const;
    BinarySearchTree<T, K, Compare>& operator+=(const std::pair<K, T>& item);

    std::unique_ptr<BinarySearchTree<T, K, Compare>> GetSubtree(const K& key) const;
    bool ContainsSubtree(const BinarySearchTree<T, K, Compare>& subtree,
                         bool (*equal)(const T&, const T&) = EqualValues<T>) const;

    const Compare& Comparator() const { return compare; }
    std::size_t GetCount() const override;
    int GetHeight() const override;
    const T& GetRoot() const override;
    const K& GetRootKey() const override;
    void Clear() override;
    void Print(std::ostream& stream, void (*write)(std::ostream&, const K&, const T&),
               std::size_t maxDepth = 8, std::size_t maxNodes = 100) const override;
    bool IsValid() const;
    std::unique_ptr<IEnumerator<T, K>> GetEnumerator(TraversalOrder order = TraversalOrder::LKP) const override;

    std::unique_ptr<Tree<T, K>> Map(T (*func)(const T&)) const;
    std::unique_ptr<Tree<T, K>> Where(bool (*predicate)(const T&)) const;
    T Reduce(T (*func)(const T&, const T&), const T& startValue) const;
};

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>::BinarySearchTree(Compare compare)
    : compare(std::move(compare)), count(0), version(0)
{
    if constexpr (std::is_pointer_v<Compare>) if (compare == nullptr)
    {
        throw std::invalid_argument("BinarySearchTree: null comparator");
    }
}

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>::BinarySearchTree(const BinarySearchTree<T, K, Compare>& other)
    : compare(other.compare), count(0), version(0)
{
    this->root = this->CloneNode(other.root.get(), this->count);
}

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>::BinarySearchTree(BinarySearchTree<T, K, Compare>&& other) noexcept(std::is_nothrow_move_constructible_v<Compare>)
    : compare(std::move_if_noexcept(other.compare)), root(std::move(other.root)), count(other.count), version(0)
{
    other.count = 0;
    ++other.version;
}

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>& BinarySearchTree<T, K, Compare>::operator=(const BinarySearchTree<T, K, Compare>& other)
{
    if (this != &other)
    {
        BinarySearchTree<T, K, Compare> copy(other);
        this->compare = copy.compare;
        this->root = std::move(copy.root);
        this->count = copy.count;
        ++this->version;
    }
    return *this;
}

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>& BinarySearchTree<T, K, Compare>::operator=(BinarySearchTree<T, K, Compare>&& other) noexcept(std::is_nothrow_move_assignable_v<Compare>)
{
    if (this != &other)
    {
        this->compare = std::move(other.compare);
        this->root = std::move(other.root);
        this->count = other.count;
        other.count = 0;
        ++this->version;
        ++other.version;
    }
    return *this;
}

template<typename T, typename K, typename Compare>
int BinarySearchTree<T, K, Compare>::NodeHeight(const Node* node) const
{
    return node == nullptr ? 0 : node->height;
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::UpdateHeight(Node* node)
{
    node->height = 1 + std::max(this->NodeHeight(node->left.get()), this->NodeHeight(node->right.get()));
}

template<typename T, typename K, typename Compare>
int BinarySearchTree<T, K, Compare>::GetBalance(const Node* node) const
{
    return this->NodeHeight(node->right.get()) - this->NodeHeight(node->left.get());
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::RotateLeft(std::unique_ptr<Node>& node)
{
    std::unique_ptr<Node> newRoot = std::move(node->right);
    node->right = std::move(newRoot->left);
    this->UpdateHeight(node.get());
    newRoot->left = std::move(node);
    this->UpdateHeight(newRoot.get());
    node = std::move(newRoot);
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::RotateRight(std::unique_ptr<Node>& node)
{
    std::unique_ptr<Node> newRoot = std::move(node->left);
    node->left = std::move(newRoot->right);
    this->UpdateHeight(node.get());
    newRoot->right = std::move(node);
    this->UpdateHeight(newRoot.get());
    node = std::move(newRoot);
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::Balance(std::unique_ptr<Node>& node)
{
    this->UpdateHeight(node.get());
    if (this->GetBalance(node.get()) > 1)
    {
        if (this->GetBalance(node->right.get()) < 0)
        {
            this->RotateRight(node->right);
        }
        this->RotateLeft(node);
    }
    else if (this->GetBalance(node.get()) < -1)
    {
        if (this->GetBalance(node->left.get()) > 0)
        {
            this->RotateLeft(node->left);
        }
        this->RotateRight(node);
    }
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::InsertNode(std::unique_ptr<Node>& node, K& key, T& value)
{
    if (node == nullptr)
    {
        node = std::make_unique<Node>(std::move_if_noexcept(key),std::move_if_noexcept(value));
        return true;
    }

    bool inserted;
    if (this->compare(key, node->key))
    {
        inserted = this->InsertNode(node->left, key, value);
    }
    else if (this->compare(node->key, key))
    {
        inserted = this->InsertNode(node->right, key, value);
    }
    else
    {
        return false;
    }

    if (inserted)
    {
        this->Balance(node);
    }
    return inserted;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::Insert(K key, T value)
{
    if (this->compare(key, key))
    {
        throw std::invalid_argument("BinarySearchTree::Insert: comparator must be strict");
    }
    if (this->count + 1 == 0)
    {
        throw std::length_error("BinarySearchTree::Insert: too many nodes");
    }

    bool inserted = this->InsertNode(this->root, key, value);
    if (inserted)
    {
        ++this->count;
        ++this->version;
    }
    return inserted;
}

template<typename T, typename K, typename Compare>
std::unique_ptr<typename BinarySearchTree<T, K, Compare>::Node> BinarySearchTree<T, K, Compare>::DetachMin(std::unique_ptr<Node>& node)
{
    if (node->left == nullptr)
    {
        std::unique_ptr<Node> result = std::move(node);
        node = std::move(result->right);
        return result;
    }

    std::unique_ptr<Node> result = this->DetachMin(node->left);
    this->Balance(node);
    return result;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::RemoveNode(std::unique_ptr<Node>& node, const K& key)
{
    if (node == nullptr)
    {
        return false;
    }

    bool removed;
    if (this->compare(key, node->key))
    {
        removed = this->RemoveNode(node->left, key);
    }
    else if (this->compare(node->key, key))
    {
        removed = this->RemoveNode(node->right, key);
    }
    else
    {
        std::unique_ptr<Node> oldRoot = std::move(node);
        if (oldRoot->left == nullptr)
        {
            node = std::move(oldRoot->right);
        }
        else if (oldRoot->right == nullptr)
        {
            node = std::move(oldRoot->left);
        }
        else
        {
            node = this->DetachMin(oldRoot->right);
            node->left = std::move(oldRoot->left);
            node->right = std::move(oldRoot->right);
        }
        removed = true;
    }

    if (removed && node != nullptr)
    {
        this->Balance(node);
    }
    return removed;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::Update(const K& key, T value)
{
    std::unique_ptr<Node>* link = &this->root;
    while (*link != nullptr)
    {
        Node* node = link->get();
        if (this->compare(key, node->key)) { link = &node->left; }
        else if (this->compare(node->key, key)) { link = &node->right; }
        else
        {
            if constexpr (std::is_nothrow_move_assignable_v<T> || !std::is_copy_constructible_v<K>) { node->data = std::move(value); }
            else if constexpr (std::is_nothrow_copy_assignable<T>::value) { node->data = value; }
            else
            {
                // Новый узел строится до изменения дерева: копирование T может бросить исключение.
                auto replacement = std::make_unique<Node>(node->key,std::move_if_noexcept(value));
                replacement->height = node->height;
                replacement->left = std::move(node->left);
                replacement->right = std::move(node->right);
                *link = std::move(replacement);
            }
            ++this->version;
            return true;
        }
    }
    return false;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::Remove(const K& key)
{
    bool removed = this->RemoveNode(this->root, key);
    if (removed)
    {
        --this->count;
        ++this->version;
    }
    return removed;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::Contains(const K& key) const
{
    return this->FindNode(key) != nullptr;
}

template<typename T, typename K, typename Compare>
const T& BinarySearchTree<T, K, Compare>::Get(const K& key) const
{
    const Node* node = this->FindNode(key);
    if (node == nullptr)
    {
        throw std::out_of_range("BinarySearchTree::Get: key not found");
    }

    return node->data;
}

template<typename T, typename K, typename Compare>
const T* BinarySearchTree<T, K, Compare>::Find(const K& key) const
{
    const Node* node = this->FindNode(key);
    return node == nullptr ? nullptr : &node->data;
}

template<typename T, typename K, typename Compare>
std::size_t BinarySearchTree<T, K, Compare>::GetCount() const
{
    return this->count;
}

template<typename T, typename K, typename Compare>
int BinarySearchTree<T, K, Compare>::GetHeight() const
{
    return this->root == nullptr ? 0 : this->root->height;
}

template<typename T, typename K, typename Compare>
const T& BinarySearchTree<T, K, Compare>::GetRoot() const
{
    if (this->root == nullptr)
    {
        throw std::out_of_range("BinarySearchTree::GetRoot: tree is empty");
    }

    return this->root->data;
}

template<typename T, typename K, typename Compare>
const K& BinarySearchTree<T, K, Compare>::GetRootKey() const
{
    if (this->root == nullptr)
    {
        throw std::out_of_range("BinarySearchTree::GetRootKey: tree is empty");
    }

    return this->root->key;
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::Clear()
{
    if (this->root != nullptr)
    {
        this->root.reset();
        this->count = 0;
        ++this->version;
    }
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::Print(std::ostream& stream, void (*write)(std::ostream&, const K&, const T&),
                                 std::size_t maxDepth, std::size_t maxNodes) const
{
    if (write == nullptr || maxDepth == 0 || maxNodes == 0)
    {
        throw std::invalid_argument("BinarySearchTree::Print: invalid writer or limits");
    }
    if (this->root == nullptr)
    {
        stream << "Дерево пусто.\n";
        return;
    }

    struct Frame
    {
        const Node* node;
        std::string prefix;
        std::size_t depth;
        bool last;
        const char* label;
    };
    Stack<Frame> frames;
    frames.Push(Frame{this->root.get(), "", 1, true, "К"});
    std::size_t shown = 0;
    while (!frames.IsEmpty() && shown < maxNodes)
    {
        Frame frame = frames.Top();
        frames.Pop();
        stream << frame.prefix;
        if (frame.depth > 1) { stream << (frame.last ? "└── " : "├── "); }
        stream << frame.label << ": ";
        write(stream, frame.node->key, frame.node->data);
        stream << '\n';
        ++shown;
        if (frame.depth == maxDepth) { continue; }

        std::string prefix = frame.prefix;
        if (frame.depth > 1) { prefix += frame.last ? "    " : "│   "; }
        if (frame.node->right != nullptr)
        {
            frames.Push(Frame{frame.node->right.get(), prefix, frame.depth + 1, true, "П"});
        }
        if (frame.node->left != nullptr)
        {
            frames.Push(Frame{frame.node->left.get(), prefix, frame.depth + 1,
                              frame.node->right == nullptr, "Л"});
        }
    }
    if (shown < this->count)
    {
        stream << "... Показано " << shown << " из " << this->count << " узлов (ограничение вывода).\n";
    }
}

template<typename T, typename K, typename Compare>
int BinarySearchTree<T, K, Compare>::CheckNode(const Node* node, const K* lower, const K* upper,
                                    std::size_t& nodeCount) const
{
    if (node == nullptr) { return 0; }
    if ((lower != nullptr && !this->compare(*lower, node->key)) ||
        (upper != nullptr && !this->compare(node->key, *upper))) { return -1; }

    int leftHeight = this->CheckNode(node->left.get(), lower, &node->key, nodeCount);
    int rightHeight = this->CheckNode(node->right.get(), &node->key, upper, nodeCount);
    if (leftHeight < 0 || rightHeight < 0 || leftHeight > rightHeight + 1 || rightHeight > leftHeight + 1)
    {
        return -1;
    }
    int height = 1 + std::max(leftHeight, rightHeight);
    if (node->height != height) { return -1; }
    ++nodeCount;
    return height;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::IsValid() const
{
    std::size_t nodeCount = 0;
    return this->CheckNode(this->root.get(), nullptr, nullptr, nodeCount) >= 0 && nodeCount == this->count;
}

template<typename T, typename K, typename Compare>
std::unique_ptr<IEnumerator<T, K>> BinarySearchTree<T, K, Compare>::GetEnumerator(TraversalOrder order) const
{
    return std::make_unique<Enumerator>(*this, order);
}

template<typename T, typename K, typename Compare>
const typename BinarySearchTree<T, K, Compare>::Node* BinarySearchTree<T, K, Compare>::FindNode(const K& key) const
{
    const Node* current = this->root.get();
    while (current != nullptr)
    {
        if (this->compare(key, current->key))
        {
            current = current->left.get();
        }
        else if (this->compare(current->key, key))
        {
            current = current->right.get();
        }
        else
        {
            return current;
        }
    }

    return nullptr;
}

template<typename T, typename K, typename Compare>
const T& BinarySearchTree<T, K, Compare>::operator[](const K& key) const
{
    return this->Get(key);
}

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>& BinarySearchTree<T, K, Compare>::operator+=(const std::pair<K, T>& item)
{
    this->Insert(item.first, item.second);
    return *this;
}

template<typename T, typename K, typename Compare>
std::unique_ptr<typename BinarySearchTree<T, K, Compare>::Node> BinarySearchTree<T, K, Compare>::CloneNode(
    const Node* node, std::size_t& nodeCount) const
{
    if (node == nullptr) { return nullptr; }
    std::unique_ptr<Node> result = std::make_unique<Node>(node->key, node->data);
    result->left = this->CloneNode(node->left.get(), nodeCount);
    result->right = this->CloneNode(node->right.get(), nodeCount);
    result->height = node->height;
    ++nodeCount;
    return result;
}

template<typename T, typename K, typename Compare>
std::unique_ptr<BinarySearchTree<T, K, Compare>> BinarySearchTree<T, K, Compare>::GetSubtree(const K& key) const
{
    const Node* node = this->FindNode(key);
    if (node == nullptr) { throw std::out_of_range("BinarySearchTree::GetSubtree: key not found"); }
    std::unique_ptr<BinarySearchTree<T, K, Compare>> result = std::make_unique<BinarySearchTree<T, K, Compare>>(this->compare);
    result->root = this->CloneNode(node, result->count);
    return result;
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::EqualNodes(const Node* left, const Node* right,
                                      bool (*equal)(const T&, const T&)) const
{
    if (left == nullptr || right == nullptr) { return left == right; }
    return !this->compare(left->key, right->key) && !this->compare(right->key, left->key) &&
           equal(left->data, right->data) &&
           this->EqualNodes(left->left.get(), right->left.get(), equal) &&
           this->EqualNodes(left->right.get(), right->right.get(), equal);
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::ContainsSubtree(const BinarySearchTree<T, K, Compare>& subtree,
                                           bool (*equal)(const T&, const T&)) const
{
    if (equal == nullptr) { throw std::invalid_argument("BinarySearchTree::ContainsSubtree: null equality function"); }
    if (subtree.root == nullptr) { return true; }
    if (subtree.count > this->count) { return false; }
    return this->EqualNodes(this->FindNode(subtree.root->key), subtree.root.get(), equal);
}

template<typename T, typename K, typename Compare>
std::unique_ptr<Tree<T, K>> BinarySearchTree<T, K, Compare>::Map(T (*func)(const T&)) const
{
    if (func == nullptr)
    {
        throw std::invalid_argument("BinarySearchTree::Map: null function");
    }

    std::unique_ptr<Tree<T, K>> result = std::make_unique<BinarySearchTree<T, K, Compare>>(this->compare);
    Enumerator enumerator(*this);
    while (enumerator.MoveNext())
    {
        T value = func(enumerator.GetCurrent());
        result->Insert(enumerator.GetCurrentKey(), value);
    }
    return result;
}

template<typename T, typename K, typename Compare>
std::unique_ptr<Tree<T, K>> BinarySearchTree<T, K, Compare>::Where(bool (*predicate)(const T&)) const
{
    if (predicate == nullptr)
    {
        throw std::invalid_argument("BinarySearchTree::Where: null predicate");
    }

    std::unique_ptr<Tree<T, K>> result = std::make_unique<BinarySearchTree<T, K, Compare>>(this->compare);
    Enumerator enumerator(*this);
    while (enumerator.MoveNext())
    {
        if (predicate(enumerator.GetCurrent()))
        {
            result->Insert(enumerator.GetCurrentKey(), enumerator.GetCurrent());
        }
    }
    return result;
}

template<typename T, typename K, typename Compare>
T BinarySearchTree<T, K, Compare>::Reduce(T (*func)(const T&, const T&), const T& startValue) const
{
    if (func == nullptr)
    {
        throw std::invalid_argument("BinarySearchTree::Reduce: null function");
    }

    T result = startValue;
    Enumerator enumerator(*this);
    while (enumerator.MoveNext())
    {
        result = func(enumerator.GetCurrent(), result);
    }
    return result;
}

template<typename T, typename K, typename Compare>
BinarySearchTree<T, K, Compare>::Enumerator::Enumerator(const BinarySearchTree<T, K, Compare>& tree, TraversalOrder order)
    : current(nullptr), tree(tree), expectedVersion(tree.version)
{
    switch (order)
    {
        case TraversalOrder::KLP:
            this->steps = "KLP";
            break;
        case TraversalOrder::KPL:
            this->steps = "KPL";
            break;
        case TraversalOrder::LKP:
            this->steps = "LKP";
            break;
        case TraversalOrder::LPK:
            this->steps = "LPK";
            break;
        case TraversalOrder::PLK:
            this->steps = "PLK";
            break;
        case TraversalOrder::PKL:
            this->steps = "PKL";
            break;
        default:
            throw std::invalid_argument("Enumerator: invalid traversal order");
    }
    if (tree.root != nullptr)
    {
        this->frames.Push(Frame(tree.root.get()));
    }
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::Enumerator::CheckVersion() const
{
    if (this->tree.version != this->expectedVersion)
    {
        throw std::logic_error("Enumerator: tree changed");
    }
}

template<typename T, typename K, typename Compare>
void BinarySearchTree<T, K, Compare>::Enumerator::CheckCurrent() const
{
    this->CheckVersion();
    if (this->current == nullptr)
    {
        throw std::out_of_range("Enumerator: no current element");
    }
}

template<typename T, typename K, typename Compare>
bool BinarySearchTree<T, K, Compare>::Enumerator::MoveNext()
{
    this->CheckVersion();
    this->current = nullptr;
    while (!this->frames.IsEmpty())
    {
        Frame& frame = this->frames.Top();
        if (frame.nextStep == this->steps.size())
        {
            this->frames.Pop();
            continue;
        }

        char action = this->steps[frame.nextStep];
        ++frame.nextStep;
        if (action == 'K')
        {
            this->current = frame.node;
            return true;
        }

        const Node* child = nullptr;
        if (action == 'L')
        {
            child = frame.node->left.get();
        }
        else
        {
            child = frame.node->right.get();
        }
        if (child != nullptr)
        {
            this->frames.Push(Frame(child));
        }
    }
    return false;
}

template<typename T, typename K, typename Compare>
const T& BinarySearchTree<T, K, Compare>::Enumerator::GetCurrent() const
{
    this->CheckCurrent();
    return this->current->data;
}

template<typename T, typename K, typename Compare>
const K& BinarySearchTree<T, K, Compare>::Enumerator::GetCurrentKey() const
{
    this->CheckCurrent();
    return this->current->key;
}

#endif
