#pragma once

// Factory presets: places, not settings. Values are slider positions 0..100 in the order
// Space, Surface, Distance, Texture, Motion.

#include <array>

namespace fiverb
{

struct Preset
{
    const char* name;
    std::array<float, 5> values;
};

inline constexpr std::array<Preset, 8> kPresets {{
    { "Late Chapel",      { 78, 30, 70, 15, 35 } },
    { "Wooden Booth",     { 15, 25, 10, 30,  5 } },
    { "Living Room",      { 30, 20, 35, 25, 15 } },
    { "Tiled Stairwell",  { 40, 85, 50, 70, 10 } },
    { "Concrete Garage",  { 55, 75, 60, 55, 20 } },
    { "Glass Atrium",     { 70, 95, 55, 30, 30 } },
    { "Underwater Hall",  { 90, 10, 85,  5, 90 } },
    { "Old Spring Tank",  { 30, 70, 35, 95, 55 } },
}};

} // namespace fiverb
