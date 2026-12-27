#pragma once
#include "spawn_menu.hpp"
#include <array>

#ifdef URBAN_VEHICLE_CATALOG
#include "urban_vehicle_catalog.generated.hpp"
#else
namespace urban {
#ifdef URBAN_M8_FRONT_SPAWN_PREVIEW
inline constexpr const char* catalog_version = "0.1.6";
inline constexpr std::array<Vehicle,3> configured_vehicles{{
    {0x2F216C34E5EDC799ull,"BMW M3 E92","Spawn the BMW M3 E92 directly in front of you."},
    {0x78DBBA053A0AF651ull,"BMW M8","Spawn the BMW M8 directly in front of you."},
    {0xB279398A89E0F68Full,"Nissan Skyline GT-R R32","Spawn the R32 directly in front of you."}
}};
#elif defined(URBAN_FRONT_SPAWN_PREVIEW)
inline constexpr const char* catalog_version = "0.1.5";
inline constexpr std::array<Vehicle,2> configured_vehicles{{
    {0x2F216C34E5EDC799ull,"BMW M3 E92","Spawn the BMW M3 E92 directly in front of you."},
    {0xB279398A89E0F68Full,"Nissan Skyline GT-R R32","Spawn the R32 directly in front of you."}
}};
#elif defined(URBAN_SOURCE_SEAT_PREVIEW)
inline constexpr const char* catalog_version = "0.1.3";
inline constexpr std::array<Vehicle,1> configured_vehicles{{{0xB279398A89E0F68Full,"R32 body and seats preview",
    "Source body and seats with donor wheels. Lower LODs, paint and crash behavior are still in development."}}};
#elif defined(URBAN_SOURCE_BODY_PROTOTYPE)
inline constexpr const char* catalog_version = "0.1.2";
inline constexpr std::array<Vehicle,1> configured_vehicles{{{0xB279398A89E0F68Full,"R32 partial body prototype",
    "Partial R32 main body only. Separate seats, wheels, right lamp, lower LODs and collision are not ported."}}};
#else
// Keep the default donor label and package identity unchanged.
inline constexpr const char* catalog_version = "0.1.1";
inline constexpr std::array<Vehicle,1> configured_vehicles{{{0xB279398A89E0F68Full,"Native Elegy donor prototype",
    "Development vehicle with a separate identity; Urban body conversion is still in progress."}}};
#endif
}
#endif
