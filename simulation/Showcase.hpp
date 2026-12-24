#pragma once
#include "Simulator.hpp"

namespace solar::Showcase
{
constexpr Address Earth = 1, EarthRelay = 2, Moon = 3, MoonRelay = 4, Mars = 5, MarsRelay = 6, Phobos = 7,
                  Ceres = 8;
std::unique_ptr<Simulator> Create(bool interactive = false);
Id RequestImage(Simulator& sim);
bool InterruptRelay(Simulator& sim, Id task);
} // namespace solar::Showcase
