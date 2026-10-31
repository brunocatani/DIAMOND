#pragma once
#include <array>

namespace diamond {
    enum class ChamberEjection { LiveRound, SpentCase };
    struct ChamberEjectionPlacement {
        std::array<float,3> positionGame{};
        // World-space delta from the closed chamber to its current open pose.
        // Apply it to native casing orientation and velocity, retaining the
        // native model's own axis convention instead of assuming it matches HKX.
        std::array<float,9> rotationDelta{1,0,0,0,1,0,0,0,1};
    };
}
