#include "rvc/default_avoid_strategy.hpp"

namespace rvc {
Direction DefaultAvoidStrategy::decideDirection(bool front, bool left) {
    if (front && left) {
        return Direction::RIGHT;
    }

    if (front) {
        return Direction::LEFT;
    }
    return Direction::FORWARD;
}

bool DefaultAvoidStrategy::needsReverse(bool /*front*/, bool /*left*/) {
    return false;
}
} // namespace rvc
