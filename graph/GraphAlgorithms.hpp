#pragma once
#include <cmath>
#include "BinaryHeap.hpp"
#include "GraphTraversal.hpp"

template<typename Data>
struct Transition
{
    double start, ready;
    Data data;
};

template<typename Data>
struct PathStep
{
    std::size_t from, to;
    std::uint64_t id;
    Transition<Data> transition;
};

template<typename Data>
struct PathResult
{
    SearchStatus status = SearchStatus::UnknownVertex;
    std::uint64_t version = 0;
    const void* owner=nullptr;
    template<class G> bool IsCurrent(const G& g) const { return owner==&g && version==g.GetVersion(); }
    double value = 0;
    ArraySequence<std::shared_ptr<const PathStep<Data>>> steps;
};

namespace graph_detail
{
    struct Label
    {
        double value;
        std::size_t vertex;
        bool operator<(const Label& other) const
        {
            return value == other.value ? vertex < other.vertex : value < other.value;
        }
    };

    template<typename Data, typename G, typename Rule>
    PathResult<Data> Search(const G& g, const typename G::KeyType& from, const typename G::KeyType& to,
                            double initial, ArcFilter filter, Rule rule)
    {
        if (!std::isfinite(initial)) { throw std::invalid_argument("Invalid initial time"); }
        typename G::ReadGuard read(g);
        PathResult<Data> result;
        result.owner=&g;
        result.version = g.GetVersion();
        auto source = g.FindVertexIndex(from);
        auto goal = g.FindVertexIndex(to);
        if (!source || !goal) { return result; }
        if (filter == ArcFilter::Active && !g.IsVertexActive(from))
        {
            result.status = SearchStatus::InactiveStart;
            return result;
        }
        using Step = PathStep<Data>;
        ArraySequence<double> distances;
        ArraySequence<std::shared_ptr<const Step>> previous;
        for (std::size_t i = 0; i < g.GetVertexCount(); ++i)
        {
            distances.Append(std::numeric_limits<double>::infinity());
            previous.Append(nullptr);
        }
        BinaryHeap<Label> queue;
        distances.Get(*source) = initial;
        queue.Push({initial, *source});
        while (!queue.IsEmpty())
        {
            auto current = queue.Pop();
            if (current.value != distances.Get(current.vertex)) { continue; }
            if (current.vertex == *goal) { break; }
            g.ForEachOutgoing(current.vertex, [&](auto arc)
            {
                // A temporal rule may also use data from the selected predecessor.
                auto next = [&]{
                    if constexpr (std::is_invocable_v<Rule,decltype(arc),double,const Data*>)
                    {
                        const auto& step=previous.Get(current.vertex);
                        return rule(arc,current.value,step ? &step->transition.data : nullptr);
                    }
                    else return rule(arc,current.value);
                }();
                if (!next) { return; }
                if (!std::isfinite(next->start) || !std::isfinite(next->ready) ||
                    next->start < current.value || next->ready < next->start)
                    { throw std::invalid_argument("Invalid transition"); }

                if (next->ready >= distances.Get(arc.to)) { return; }
                distances.Get(arc.to) = next->ready;
                previous.Get(arc.to).reset(new Step{arc.from, arc.to, arc.id, *next});
                queue.Push({next->ready, arc.to});
            }, filter);
        }
        result.value = distances.Get(*goal);
        if (!std::isfinite(result.value)) { result.status = SearchStatus::Unreachable; return result; }
        for (auto i = *goal; i != *source; i = previous.Get(i)->from) { result.steps.Append(previous.Get(i)); }
        auto n = result.steps.GetLength();
        for (std::size_t i = 0; i < n / 2; ++i)
            { std::swap(result.steps.Get(i), result.steps.Get(n - 1 - i)); }
        result.status = SearchStatus::Found;
        return result;
    }
}

// Правило возвращает минимальное достижимое время готовности с учётом ожидания (FIFO).
template<typename Data, typename G, typename Rule>
PathResult<Data> FindEarliestArrival(const G& g, const typename G::KeyType& a, const typename G::KeyType& b,
                                     double time, Rule rule)
{
    return graph_detail::Search<Data>(g, a, b, time, ArcFilter::All, rule);
}

template<typename G, typename Cost>
PathResult<double> Dijkstra(const G& g, const typename G::KeyType& a, const typename G::KeyType& b, Cost cost)
{
    return graph_detail::Search<double>(g, a, b, 0, ArcFilter::Active,
        [&](auto arc, double value) -> std::optional<Transition<double>>
        {
            std::optional<double> weight = cost(arc);
            if (!weight) { return {}; }
            if (!std::isfinite(*weight) || *weight < 0) { throw std::invalid_argument("Invalid weight"); }
            return Transition<double>{value, value + *weight, *weight};
        });
}
