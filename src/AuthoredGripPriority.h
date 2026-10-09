#pragma once
namespace diamond {
// Authored grips must out-rank ROCK's generic priority-100 grab pose across
// mounted, rail and loose-object ownership. World targets still use solved
// object placement; operating parts publish fingers only, never a fixed wrist.
inline constexpr int kAuthoredGripPriority=120;
}
