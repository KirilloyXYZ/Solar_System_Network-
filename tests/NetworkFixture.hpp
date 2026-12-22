#pragma once
#include "../network/Network.hpp"
namespace solar {
// Inject deterministic state for isolated protocol and routing tests.
struct NetworkFixture
{
    static void AddEvent(Network& n,Episode e) { n.events.Append(e); n.Invalidate(); }
    static Station& StationAt(Network& n,Address id) { return n.MutableStation(id); }
    static void SetProfile(Network& n,Address a,Address b,const Channel& c) { n.graph.SetArcData(a,b,c); }
};
}
