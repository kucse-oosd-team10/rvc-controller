#include "rvc/default_avoid_strategy.hpp"

#include <gtest/gtest.h>

using namespace rvc;

TEST(AvoidStrategyTest, NoObstacle) {
    DefaultAvoidStrategy strategy;
    EXPECT_EQ(strategy.decideDirection(false, false), Direction::FORWARD);
    EXPECT_FALSE(strategy.needsReverse(false, false));
}

TEST(AvoidStrategyTest, FrontOnlyReturnsLeft) {
    DefaultAvoidStrategy strategy;
    EXPECT_EQ(strategy.decideDirection(true, false), Direction::LEFT);
    EXPECT_FALSE(strategy.needsReverse(true, false));
}

TEST(AvoidStrategyTest, FrontAndLeftBlockReturnsRight) {
    DefaultAvoidStrategy strategy;
    EXPECT_EQ(strategy.decideDirection(true, true), Direction::RIGHT);
    EXPECT_FALSE(strategy.needsReverse(true, true));
}

// R10 regression: (F,T) must fall through to FORWARD, not LEFT
TEST(AvoidStrategyTest, LeftOnlyReturnsForward) {
    DefaultAvoidStrategy strategy;
    EXPECT_EQ(strategy.decideDirection(false, true), Direction::FORWARD);
    EXPECT_FALSE(strategy.needsReverse(false, true));
}
