#include <iostream>
#include "GraphTests.hpp"
#include "PhysicsTests.hpp"
#include "NetworkTests.hpp"
#include "PlannerTests.hpp"
#include "ProtocolTests.hpp"
#include "SimulationTests.hpp"

int main()
{
    try
    {
        TestStorage();
        TestSearch(); TestPhysics(); TestNetwork(); TestPlanner(); TestProtocol(); TestSimulation();
        std::cout << "All tests passed\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
