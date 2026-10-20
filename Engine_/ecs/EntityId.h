#pragma once
#include <cstdint>
#include <limits>

// Entity-Handle des Alt-ECS. flecs bringt seinen eigenen Typ mit
// (flecs::entity_t), aber viele Components und Schnittstellen tragen noch
// diesen Alias — deshalb bleibt er als eigener kleiner Header erhalten.
// Die frühere EntityManager-Klasse ist entfallen: sie hatte keine Aufrufer mehr.
using Entity = uint32_t;
inline constexpr Entity kInvalidEntity = std::numeric_limits<Entity>::max();
