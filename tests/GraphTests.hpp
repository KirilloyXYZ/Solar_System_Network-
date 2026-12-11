#pragma once
#include "../graph/DynamicGraph.hpp"

inline void Check(bool ok, const char* message)
{
    if (!ok) { throw std::runtime_error(message); }
}

template<typename Exception, typename Action>
void CheckThrows(Action action)
{
    try { action(); }
    catch (const Exception&) { return; }
    throw std::runtime_error("Expected exception");
}

template<typename T>
class FailingSequence : public ArraySequence<T>
{
public:
    void Append(const T&) override { throw std::runtime_error("Append failed"); }
};

template<typename T>
std::unique_ptr<IndexedSequence<T>> FailList() { return std::make_unique<FailingSequence<T>>(); }

struct TestKey
{
    int value;
    static inline int copies = -1;
    explicit TestKey(int value) : value(value) { }
    TestKey(const TestKey& other) : value(other.value)
    {
        if (copies == 0) { throw std::runtime_error("Copy failed"); }
        if (copies > 0) { --copies; }
    }
    bool operator<(const TestKey& other) const { return value < other.value; }
    TestKey& operator=(const TestKey&) = delete;
};

using TestGraph = DynamicGraph<int, int, double>;

inline void TestStorage()
{
    TestGraph g;
    g.AddVertex(1, 42);
    auto* stored = &g.GetVertexKey(0);
    g.AddVertex(2, 0);
    auto id = g.AddArc(1, 2, 3);
    auto* weight = &g.GetArcData(1, 2);
    for (int i = 3; i <= 100; ++i)
    {
        g.AddVertex(i, 0);
        g.AddArc(1, i, i);
        g.AddArc(i, 2, i);
    }
    Check(&g.GetVertexKey(0) == stored && &g.GetArcData(1, 2) == weight, "Stable addresses");
    auto version = g.GetVersion();
    CheckThrows<std::invalid_argument>([&]{ g.AddArc(1, 2, 4); });
    CheckThrows<std::invalid_argument>([&]{ g.AddArc(1, 1, 4); });
    CheckThrows<std::invalid_argument>([&]{ g.AddVertex(1, 2); });
    CheckThrows<std::out_of_range>([&]{ g.RemoveVertex(-1); });
    Check(g.GetVersion() == version, "Failed edit");
    g.AddArc(2, 1, 5);
    g.SetArcActive(1, 2, false);
    Check(!g.IsArcActive(1, 2) && g.IsArcActive(2, 1) && g.GetArcId(1, 2) == id, "Opposite");
    g.RemoveArc(1, 2);
    Check(g.AddArc(1, 2, 6) != id, "New ID");
    g.RemoveVertex(3);
    Check(g.FindVertexIndex(100) == 2 && g.GetArcCount() == 196, "Dense storage");
    g.RemoveVertex(100);
    g.RemoveVertex(1);
    int count = 0;
    g.ForEachIncoming(*g.FindVertexIndex(2), [&](auto arc){ Check(arc.to == 1, "Index"); ++count; });
    Check(count == 96, "Incoming count");
    g.RemoveVertex(2);
    Check(!g.GetArcCount(), "No arcs");

    TestGraph fail(CreateTreeDictionary, CreateArraySequence, CreateArraySequence, FailList);
    fail.AddVertex(1, 1);
    fail.AddVertex(2, 2);
    CheckThrows<std::runtime_error>([&]{ fail.AddArc(1, 2, 1); });
    Check(!fail.ContainsArc(1, 2) && fail.GetVersion() == 2, "Arc rollback");

    DynamicGraph<TestKey, int, TestKey> other;
    TestKey a(1), b(2);
    other.AddVertex(a, 5);
    TestKey::copies = 1;
    CheckThrows<std::runtime_error>([&]{ other.AddVertex(b, 7); });
    TestKey::copies = -1;
    Check(other.GetVertexCount() == 1 && other.GetVersion() == 1, "Dictionary rollback");
    other.AddVertex(b, 0);
    other.AddArc(a, b, b);
    TestKey::copies = 0;
    CheckThrows<std::runtime_error>([&]{ other.SetArcData(a, b, a); });
    TestKey::copies = -1;
    Check(other.GetArcData(a, b).value == 2 && other.GetVersion() == 3, "Strong update");
}

#include "../graph/GraphAlgorithms.hpp"
#include <random>
inline void TestSearch()
{
    TestGraph g;
    auto cost = [](auto arc){ return arc.data; };
    for (int i = 0; i < 6; ++i) { g.AddVertex(i, 0); }
    g.AddArc(0, 1, 0);
    g.AddArc(1, 2, 4);
    g.AddArc(0, 2, 10);
    Check(Dijkstra(g, 0, 2, cost).value == 4 && BFS(g, 0).parent.Get(2) == 0, "Weights");
    Check(DFS(g, 0).parent.Get(2) == 1 && !IsReachable(g, 2, 0), "Directed DFS");
    Check(Dijkstra(g, 0, 0, cost).steps.GetLength() == 0, "Empty path");
    Check(Dijkstra(g, -1, 0, cost).status == SearchStatus::UnknownVertex, "Missing key");
    CheckThrows<std::invalid_argument>([&]{ Dijkstra(g, 0, 1, [](auto){ return -1; }); });
    CheckThrows<std::logic_error>([&]{ Dijkstra(g, 0, 1, [&](auto){ g.RemoveVertex(1); return 0; }); });
    g.SetVertexActive(1, false);
    g.SetArcActive(0, 2, false);
    Check(Dijkstra(g, 1, 2, cost).status == SearchStatus::InactiveStart, "Inactive");
    Check(!IsReachable(g, 0, 2), "Filter");
    auto path = FindEarliestArrival<int>(g, 0, 2, 3, [](auto arc, double t) -> std::optional<Transition<int>>
    {
        if (arc.to == 1) { return Transition<int>{t, t + 3, 0}; }
        if (arc.from == 0 || t > 30) { return {}; }
        return Transition<int>{30, 35, 1};
    });
    Check(path.value == 35 && path.steps.Get(1)->transition.data == 1, "Future arc");
    std::mt19937 gen(17);
    TestGraph graph;
    for (int i = 0; i < 8; ++i) { graph.AddVertex(i, 0); }
    int w[8][8] = {};
    for (int n = 0; n < 300; ++n)
    {
        int a = gen() % 8, b = gen() % 8;
        if (a == b) { continue; }
        if (w[a][b]) { graph.RemoveArc(a,b); w[a][b] = 0; }
        else { w[a][b] = gen() % 25 + 1; graph.AddArc(a, b, w[a][b]); }
        double d[8][8];
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 8; ++j) { d[i][j] = i == j ? 0 : w[i][j] ? w[i][j] : INFINITY; }
        for (int k = 0; k < 8; ++k)
            for (int i = 0; i < 8; ++i)
                for (int j = 0; j < 8; ++j) { d[i][j] = std::min(d[i][j], d[i][k] + d[k][j]); }
        for (int i = 0; i < 8; ++i)
        {
            Check(Dijkstra(graph,a,i,cost).value == d[a][i], "Floyd");
            Check(IsReachable(graph,a,i) == std::isfinite(d[a][i]), "Reachability");
        }
    }
    TestGraph chain;
    for (int i = 0; i < 15000; ++i)
    {
        chain.AddVertex(i, 0);
        if (i) { chain.AddArc(i - 1, i, 1); }
    }
    Check(DFS(chain, 0).order.GetLength() == 15000, "Stack");
}
