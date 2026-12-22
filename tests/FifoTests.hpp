#pragma once
#include "GraphTests.hpp"

struct Timetable
{
    int start[3], duration[3];
};

inline void TestFifo()
{
    constexpr int N = 7, end = 40;
    std::mt19937 random(17);
    for (int trial = 0; trial < 150; ++trial)
    {
        DynamicGraph<int, int, Timetable> graph;
        Timetable timetable[N][N]{};
        bool connected[N][N]{};
        for (int u = 0; u < N; ++u)
            graph.AddVertex(u, 0);
        for (int u = 0; u < N; ++u)
        {
            for (int v = 0; v < N; ++v)
            {
                if (u == v || random() % 2 == 0) continue;
                auto& times = timetable[u][v];
                connected[u][v] = true;
                for (int i = 0; i < 3; ++i)
                {
                    times.start[i] = random() % 32;
                    times.duration[i] = 1 + random() % 8;
                }
                graph.AddArc(u, v, times);
            }
        }

        // Enumerate all waits and departures independently of the graph search.
        for (int source = 0; source < N; ++source)
            for (int now : {0, 5, 13, 21})
            {
                bool reached[end + 1][N]{};
                reached[now][source] = true;
                for (int t = now; t < end; ++t)
                    for (int u = 0; u < N; ++u)
                    {
                        if (!reached[t][u]) continue;
                        reached[t + 1][u] = true;
                        for (int v = 0; v < N; ++v)
                        {
                            if (!connected[u][v]) continue;
                            const auto& times = timetable[u][v];
                            for (int i = 0; i < 3; ++i)
                                if (times.start[i] == t) reached[t + times.duration[i]][v] = true;
                        }
                    }
                for (int v = 0; v < N; ++v)
                {
                    auto rule = [](auto arc, double t)
                    {
                        std::optional<Transition<int>> best;
                        const auto& times = arc.Data();
                        for (int i = 0; i < 3; ++i)
                        {
                            int start = times.start[i], arrival = start + times.duration[i];
                            if (start >= t && (!best || best->ready > arrival))
                                best = Transition<int>{double(start), double(arrival), i};
                        }
                        return best;
                    };
                    auto result = FindEarliestArrival<int>(graph, source, v, now, rule);
                    int expected = now;
                    while (expected <= end && !reached[expected][v])
                        ++expected;
                    bool ok = expected <= end ? result.status == SearchStatus::Found && result.value == expected
                                              : result.status == SearchStatus::Unreachable;
                    Check(ok, "FIFO earliest arrival differs from enumeration");
                }
            }
    }
}
