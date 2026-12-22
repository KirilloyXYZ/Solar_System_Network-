#pragma once
#include "DynamicGraph.hpp"
#include "../lab1/Stack.hpp"

enum class SearchStatus { Found, UnknownVertex, InactiveStart, Unreachable };

struct TraversalResult
{
    SearchStatus status = SearchStatus::UnknownVertex;
    std::uint64_t version = 0;
    const void* owner=nullptr;
    template<class G> bool IsCurrent(const G& g) const { return owner==&g && version==g.GetVersion(); }
    ArraySequence<std::size_t> order;
    ArraySequence<std::optional<std::size_t>> parent;
};

template<typename Graph>
TraversalResult Traverse(const Graph& graph, const typename Graph::KeyType& key, bool depth,
                         std::optional<std::size_t> target = {})
{
    typename Graph::ReadGuard read(graph);
    TraversalResult result;
    result.owner=&graph;
    result.version = graph.GetVersion();
    auto root = graph.FindVertexIndex(key);
    if (!root) { return result; }
    if (!graph.IsVertexActive(key)) { result.status = SearchStatus::InactiveStart; return result; }

    using Index = std::size_t;
    struct Frame { Index vertex, position; };
    Stack<Frame> stack;
    ArraySequence<bool> seen;
    for (Index i = 0; i < graph.GetVertexCount(); ++i)
    {
        seen.Append(false);
        result.parent.Append(std::nullopt);
    }
    auto discover = [&](Index i, std::optional<Index> parent)
    {
        seen.Get(i) = true;
        result.order.Append(i);
        result.parent.Get(i) = parent;
        if (depth) { stack.Push({i, 0}); }
    };
    discover(*root, {});
    Index head = 0;
    while (!target || !seen.Get(*target))
    {
        if (depth)
        {
            if (stack.IsEmpty()) { break; }
            auto& top = stack.Top();
            if (top.position == graph.GetOutgoingCount(top.vertex)) { stack.Pop(); continue; }
            auto arc = graph.GetOutgoing(top.vertex, top.position++);
            if (graph.Available(arc) && !seen.Get(arc.to)) { discover(arc.to, arc.from); }
        }
        else
        {
            if (head == result.order.GetLength()) { break; }
            graph.ForEachOutgoing(result.order.Get(head++), [&](auto arc)
            {
                if (!seen.Get(arc.to)) { discover(arc.to, arc.from); }
            });
        }
    }
    result.status = target && !seen.Get(*target) ? SearchStatus::Unreachable : SearchStatus::Found;
    return result;
}

template<typename G>
TraversalResult BFS(const G& g, const typename G::KeyType& key) { return Traverse(g, key, false); }

template<typename G>
TraversalResult DFS(const G& g, const typename G::KeyType& key) { return Traverse(g, key, true); }

template<typename G>
bool IsReachable(const G& g, const typename G::KeyType& from, const typename G::KeyType& to)
{
    typename G::ReadGuard read(g);
    auto i = g.FindVertexIndex(to);
    return i && Traverse(g, from, false, i).status == SearchStatus::Found;
}
