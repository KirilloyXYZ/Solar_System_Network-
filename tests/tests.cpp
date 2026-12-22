#include <iostream>
#include "GraphTests.hpp"
#include "FifoTests.hpp"
#include "PhysicsTests.hpp"
#include "NetworkTests.hpp"
#include "PlannerTests.hpp"
#include "ProtocolTests.hpp"
#include "SimulationTests.hpp"
#include "ScenarioTests.hpp"

int main()
{
    try
    {
        TestStorage();
        TestSearch();
        TestFifo();
        TestPhysics();
        TestNetwork();
        TestPlanner();
        TestProtocol();
        TestSimulation();
        TestScenarios();
        std::cout << "All tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
