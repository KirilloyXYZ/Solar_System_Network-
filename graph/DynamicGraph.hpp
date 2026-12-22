#ifndef DYNAMICGRAPH_HPP
#define DYNAMICGRAPH_HPP

#include <cstdint>
#include <limits>
#include <optional>
#include "../lab1/ArraySequence.hpp"
#include "../lab2/TreeDictionary.hpp"

enum class ArcFilter { Active, All };

template<typename K, typename T>
std::unique_ptr<IDictionary<K, T>> CreateTreeDictionary()
{
    return std::make_unique<TreeDictionary<K, T>>();
}

template<typename Key, typename VertexData, typename ArcData>
class DynamicGraph
{
public:
    using Index = std::size_t;
    using KeyType = Key;
    using Id = std::uint64_t;

    struct ArcView
    {
        Index from, to;
        Id id;
        bool active;
        // Graph must outlive the view. Borrowed data is valid until the next mutation.
        const ArcData& Data() const
        {
            if (owner->GetVersion()!=version) throw std::logic_error("Stale arc");
            return *data;
        }
    private:
        friend class DynamicGraph;
        const DynamicGraph* owner;
        Id version;
        const ArcData* data;
        ArcView(Index a, Index b, Id id, bool active, const DynamicGraph* owner, const ArcData* data)
            :from(a),to(b),id(id),active(active),owner(owner),version(owner->GetVersion()),data(data) {}
    };

private:
    struct Vertex;
    struct Arc
    {
        Vertex* from;
        Vertex* to;
        Id id;
        Index outPosition, inPosition;
        bool active;
        std::unique_ptr<const ArcData> data;
    };

    using VertexHandle = std::unique_ptr<Vertex>;
    using ArcHandle = std::unique_ptr<Arc>;
    using Dictionary = IDictionary<Key, Vertex*>;
    template<typename T>
    using Factory = std::unique_ptr<IndexedSequence<T>> (*)();

    struct Vertex
    {
        const Key key;
        Index index;
        bool active;
        std::unique_ptr<const VertexData> data;
        std::unique_ptr<IndexedSequence<ArcHandle>> outgoing;
        std::unique_ptr<IndexedSequence<Arc*>> incoming;
    };

    Factory<ArcHandle> createOutgoing;
    Factory<Arc*> createIncoming;
    std::unique_ptr<IndexedSequence<VertexHandle>> vertices;
    std::unique_ptr<Dictionary> verticesByKey;
    Index arcCount = 0;
    Id version = 0;
    Id nextArcId = 1;
    mutable Index readers = 0;

    template<typename T>
    static std::unique_ptr<IndexedSequence<T>> Empty(Factory<T> factory)
    {
        if (!factory) { throw std::invalid_argument("Null factory"); }
        auto result = factory();
        if (!result || result->GetLength()) { throw std::invalid_argument("Expected empty sequence"); }
        return result;
    }

    void CheckWrite() const
    {
        if (readers) { throw std::logic_error("Graph is being read"); }
        if (version == std::numeric_limits<Id>::max()) { throw std::length_error("Version overflow"); }
    }

    Vertex* FindVertex(const Key& key) const
    {
        auto found = verticesByKey->Find(key);
        return found ? *found : nullptr;
    }

    Vertex& RequireVertex(const Key& key) const
    {
        auto* vertex = FindVertex(key);
        if (!vertex) { throw std::out_of_range("Unknown vertex"); }
        return *vertex;
    }

    static Arc* FindArc(Vertex& from, Vertex& to)
    {
        auto& out = *from.outgoing;
        auto& in = *to.incoming;
        if (out.GetLength() <= in.GetLength())
        {
            for (Index i = 0; i < out.GetLength(); ++i)
                if (out.Get(i)->to == &to) { return out.Get(i).get(); }
        }
        else
        {
            for (Index i = 0; i < in.GetLength(); ++i)
                if (in.Get(i)->from == &from) { return in.Get(i); }
        }
        return nullptr;
    }

    Arc& RequireArc(const Key& from, const Key& to) const
    {
        auto* arc = FindArc(RequireVertex(from), RequireVertex(to));
        if (!arc) { throw std::out_of_range("Unknown arc"); }
        return *arc;
    }

    template<typename T>
    static void Erase(IndexedSequence<T>& list, Index position, Index& lastPosition)
    {
        Index last = list.GetLength() - 1;
        if (position != last)
        {
            lastPosition = position;
            std::swap(list.Get(position), list.Get(last));
        }
        list.RemoveAt(last);
    }

    void Unlink(Arc& arc)
    {
        auto& in = *arc.to->incoming;
        auto& out = *arc.from->outgoing;
        Erase(in, arc.inPosition, in.Get(in.GetLength() - 1)->inPosition);
        // Удаляем владельца последним. Дальше обращаться к arc нельзя.
        Erase(out, arc.outPosition, out.Get(out.GetLength() - 1)->outPosition);
        --arcCount;
    }

    ArcView View(const Arc& arc) const
    {
        return {arc.from->index, arc.to->index, arc.id, arc.active, this, arc.data.get()};
    }

public:
    // A scoped read session for this single-threaded graph. Mutators reject re-entry.
    class ReadGuard
    {
    private:
        const DynamicGraph& graph;
    public:
        explicit ReadGuard(const DynamicGraph& graph) : graph(graph) { ++graph.readers; }
        ~ReadGuard() { --graph.readers; }
        ReadGuard(const ReadGuard&) = delete;
        ReadGuard& operator=(const ReadGuard&) = delete;
    };

    explicit DynamicGraph(std::unique_ptr<Dictionary> (*makeDictionary)() = CreateTreeDictionary,
                          Factory<VertexHandle> makeVertices = CreateArraySequence,
                          Factory<ArcHandle> makeOutgoing = CreateArraySequence,
                          Factory<Arc*> makeIncoming = CreateArraySequence)
        : createOutgoing(makeOutgoing), createIncoming(makeIncoming), vertices(Empty(makeVertices)),
          verticesByKey(makeDictionary ? makeDictionary() : nullptr)
    {
        if (!verticesByKey || verticesByKey->GetCount() || !makeIncoming || !makeOutgoing)
            { throw std::invalid_argument("Invalid graph storage"); }
    }

    DynamicGraph(const DynamicGraph&) = delete;
    DynamicGraph& operator=(const DynamicGraph&) = delete;
    Index GetVertexCount() const { return vertices->GetLength(); }
    Index GetArcCount() const { return arcCount; }
    Id GetVersion() const { return version; }
    // The graph owns these references. Keep a ReadGuard while retaining them across calls.
    const Key& GetVertexKey(Index i) const { return vertices->Get(i)->key; }
    const VertexData& GetVertexData(const Key& key) const { return *RequireVertex(key).data; }
    const ArcData& GetArcData(const Key& a, const Key& b) const { return *RequireArc(a, b).data; }
    bool IsVertexActive(const Key& key) const { return RequireVertex(key).active; }
    bool IsArcActive(const Key& a, const Key& b) const { return RequireArc(a, b).active; }
    Id GetArcId(const Key& a, const Key& b) const { return RequireArc(a, b).id; }
    bool ContainsVertex(const Key& key) const { return FindVertex(key) != nullptr; }
    bool ContainsArc(const Key& a, const Key& b) const
    {
        auto* u = FindVertex(a);
        auto* v = FindVertex(b);
        return u && v && FindArc(*u, *v);
    }

    std::optional<Index> FindVertexIndex(const Key& key) const
    {
        auto* vertex = FindVertex(key);
        if (vertex) { return vertex->index; }
        return std::nullopt;
    }

    void AddVertex(const Key& key, const VertexData& data, bool active = true)
    {
        CheckWrite();
        if (ContainsVertex(key)) { throw std::invalid_argument("Duplicate vertex"); }
        Index i = GetVertexCount();
        VertexHandle vertex(new Vertex{key, i, active, std::make_unique<VertexData>(data),
                                      Empty(createOutgoing), Empty(createIncoming)});
        auto* record=vertex.get();
        vertices->Append(std::move(vertex));
        try { verticesByKey->Add(record->key, record); }
        catch (...) { vertices->RemoveAt(i); throw; }
        ++version;
    }

    Id AddArc(const Key& a, const Key& b, const ArcData& data, bool active = true)
    {
        CheckWrite();
        auto& u = RequireVertex(a);
        auto& v = RequireVertex(b);
        if (&u == &v || FindArc(u, v)) { throw std::invalid_argument("Loop or duplicate arc"); }
        if (!nextArcId || arcCount == std::numeric_limits<Index>::max())
            { throw std::length_error("Arc counter overflow"); }

        Index i = u.outgoing->GetLength();
        ArcHandle arc(new Arc{&u, &v, nextArcId, i, v.incoming->GetLength(), active,
                              std::make_unique<ArcData>(data)});
        auto* record=arc.get();
        u.outgoing->Append(std::move(arc));
        try { v.incoming->Append(record); }
        catch (...) { u.outgoing->RemoveAt(i); throw; }
        ++arcCount;
        ++version;
        return nextArcId++;
    }

    void RemoveArc(const Key& a, const Key& b)
    {
        CheckWrite();
        Unlink(RequireArc(a, b));
        ++version;
    }

    void RemoveVertex(const Key& key)
    {
        CheckWrite();
        Vertex& vertex = RequireVertex(key);
        verticesByKey->Remove(key);
        auto& in = *vertex.incoming;
        auto& out = *vertex.outgoing;
        while (out.GetLength()) { Unlink(*out.Get(out.GetLength() - 1)); }
        while (in.GetLength()) { Unlink(*in.Get(in.GetLength() - 1)); }
        Erase(*vertices, vertex.index, vertices->Get(GetVertexCount() - 1)->index);
        ++version;
    }

    void SetVertexActive(const Key& key, bool active)
    {
        CheckWrite();
        auto& v = RequireVertex(key);
        if (v.active != active) { v.active = active; ++version; }
    }

    void SetArcActive(const Key& a, const Key& b, bool active)
    {
        CheckWrite();
        auto& arc = RequireArc(a, b);
        if (arc.active != active) { arc.active = active; ++version; }
    }

    void SetVertexData(const Key& key, const VertexData& data)
    {
        CheckWrite();
        auto& vertex = RequireVertex(key);
        vertex.data = std::make_unique<VertexData>(data);
        ++version;
    }

    void SetArcData(const Key& a, const Key& b, const ArcData& data)
    {
        CheckWrite();
        auto& arc = RequireArc(a, b);
        arc.data = std::make_unique<ArcData>(data);
        ++version;
    }

    void UpdateOutgoing(Index vertex,Index position,bool active,std::optional<ArcData> data)
    {
        CheckWrite();
        auto& arc=*vertices->Get(vertex)->outgoing->Get(position);
        if (!data && arc.active==active) return;
        if (data) arc.data=std::make_unique<ArcData>(std::move(*data));
        arc.active=active;
        ++version;
    }

    Index GetOutgoingCount(Index i) const { return vertices->Get(i)->outgoing->GetLength(); }
    ArcView GetOutgoing(Index i, Index position) const
    {
        return View(*vertices->Get(i)->outgoing->Get(position));
    }

    bool Available(const ArcView& arc) const
    {
        if (arc.owner!=this || arc.version!=version) throw std::logic_error("Invalid arc view");
        return arc.active && vertices->Get(arc.from)->active && vertices->Get(arc.to)->active;
    }

    template<typename Action>
    void ForEachOutgoing(Index i, Action action, ArcFilter filter = ArcFilter::Active) const
    {
        ReadGuard guard(*this);
        for (Index j = 0; j < GetOutgoingCount(i); ++j)
        {
            auto arc = GetOutgoing(i, j);
            if (filter == ArcFilter::All || Available(arc)) { action(arc); }
        }
    }

    template<typename Action>
    void ForEachIncoming(Index i, Action action, ArcFilter filter = ArcFilter::Active) const
    {
        ReadGuard guard(*this);
        auto& in = *vertices->Get(i)->incoming;
        for (Index j = 0; j < in.GetLength(); ++j)
        {
            auto arc = View(*in.Get(j));
            if (filter == ArcFilter::All || Available(arc)) { action(arc); }
        }
    }
};

#endif
