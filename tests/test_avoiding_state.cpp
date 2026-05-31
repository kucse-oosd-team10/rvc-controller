#include "rvc/avoiding_state.hpp"
#include "rvc/cleaning_manager.hpp"
#include "rvc/cleaning_state.hpp"
#include "rvc/default_avoid_strategy.hpp"
#include "rvc/dust_sensor_subject.hpp"
#include "rvc/i_cleaner.hpp"
#include "rvc/i_dust_sensor.hpp"
#include "rvc/i_motor.hpp"
#include "rvc/i_obstacle_sensor.hpp"
#include "rvc/i_rvc_state.hpp"
#include "rvc/movement_manager.hpp"
#include "rvc/obstacle_sensor_subject.hpp"
#include "rvc/off_state.hpp"
#include "rvc/rvc_controller.hpp"
#include "rvc/types.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

namespace {

class FakeMotor : public rvc::IMotor {
public:
    bool initialize() override {
        return true;
    }

    void move(rvc::Direction direction) override {
        directions.push_back(direction);
        last = direction;
    }

    rvc::Direction last{rvc::Direction::STOP};
    std::vector<rvc::Direction> directions;
};

class FakeCleaner : public rvc::ICleaner {
public:
    bool initialize() override {
        return true;
    }

    void setPower(rvc::PowerLevel level) override {
        last = level;
        callCount++;
    }

    rvc::PowerLevel last{rvc::PowerLevel::OFF};
    int callCount{0};
};

class FakeObstacleSensor : public rvc::IObstacleSensor {
public:
    bool initialize() override {
        return true;
    }

    bool isFrontDetected() override {
        front_reads++;
        if (!front_seq.empty()) {
            bool value = front_seq.front();
            front_seq.erase(front_seq.begin());
            return value;
        }
        return front_default;
    }

    bool isLeftDetected() override {
        left_reads++;
        if (!left_seq.empty()) {
            bool value = left_seq.front();
            left_seq.erase(left_seq.begin());
            return value;
        }
        return left_default;
    }

    bool front_default{false};
    bool left_default{false};
    std::vector<bool> front_seq;
    std::vector<bool> left_seq;
    int front_reads{0};
    int left_reads{0};
};

class FakeDustSensor : public rvc::IDustSensor {
public:
    bool initialize() override {
        return true;
    }

    bool isDustDetected() override {
        return false;
    }
};

class MockClock {
public:
    [[nodiscard]] std::int64_t now() const {
        return currentTime;
    }

    std::int64_t currentTime{0};
};

} // namespace

class AvoidingStateTest : public ::testing::Test {
protected:
    FakeMotor motor;
    FakeCleaner cleaner;
    FakeObstacleSensor sensor;
    FakeDustSensor dustSensor;
    rvc::DefaultAvoidStrategy strategy;
    MockClock clock;

    rvc::MovementManager mm{motor, strategy};
    rvc::CleaningManager cm{cleaner, [this] {
                                return clock.now();
                            }};
    rvc::ObstacleSensorSubject obstacleSub{sensor};
    rvc::DustSensorSubject dustSub{dustSensor};

    rvc::RVCController controller{sensor, dustSensor, motor, cleaner, mm, cm, obstacleSub, dustSub};

    static bool containsDirection(const std::vector<rvc::Direction>& dirs, rvc::Direction target) {
        return std::find(dirs.begin(), dirs.end(), target) != dirs.end();
    }
};

// 전방만 막혔을 때 후진 없이 곧바로 좌측 회피로 turn 호출이 일어난다
TEST_F(AvoidingStateTest, OnEnterFrontOnlyTurnsLeftWithoutReversing) {
    rvc::AvoidingState state{true, false};
    state.onEnter(controller);

    EXPECT_FALSE(containsDirection(motor.directions, rvc::Direction::BACKWARD));
    EXPECT_TRUE(containsDirection(motor.directions, rvc::Direction::LEFT));
}

// 전방+좌측이 막혔을 때 먼저 RIGHT 로 회전하고 SD-03 All Blocked 알고리즘을 실행한다
// sensor 가 front=F 를 즉시 반환하면 루프 없이 enterCleaning 으로 단축된다
TEST_F(AvoidingStateTest, OnEnterFrontLeftBlockedTurnsRight) {
    // front_seq: outer alt[front=T] check → false → skip outer block → enterCleaning
    sensor.front_seq = {false};

    rvc::AvoidingState state{true, true};
    state.onEnter(controller);

    EXPECT_TRUE(containsDirection(motor.directions, rvc::Direction::RIGHT));
}

// SD-03 All Blocked: front=T,left=T → turn(RIGHT) → outer alt[front=T 재확인 T] → turn(LEFT) →
// moveBackward
//        → loop: left=F → turn(LEFT) → break
// motor_history: [RIGHT, LEFT, BACKWARD, LEFT]  (AC-4 canonical trace)
TEST_F(AvoidingStateTest, OnEnterAllBlockedCanonicalTrace) {
    sensor.front_seq = {true}; // outer alt: front still T after turn(RIGHT)
    sensor.left_seq = {false}; // loop iter 1: left=F → turn(LEFT) → break

    rvc::AvoidingState state{true, true};
    state.onEnter(controller);

    const auto& d = motor.directions;
    ASSERT_GE(d.size(), 4u);
    EXPECT_EQ(d[0], rvc::Direction::RIGHT);    // executeAvoidance(T,T)→turn(RIGHT)
    EXPECT_EQ(d[1], rvc::Direction::LEFT);     // outer alt: turn(LEFT)
    EXPECT_EQ(d[2], rvc::Direction::BACKWARD); // moveBackward()
    EXPECT_EQ(d[3], rvc::Direction::LEFT);     // loop: left=F → turn(LEFT) → break
}

// SD-03 All Blocked 루프: 첫 iter left=T → turn(RIGHT) → front=T → turn(LEFT) → 2nd iter left=F →
// break Motor deduplication: iter2's turn(LEFT) is skipped (same as d[4]); next recorded move is
// moveForward() from enterCleaning().
TEST_F(AvoidingStateTest, OnEnterAllBlockedLoopTwoIterations) {
    sensor.front_seq = {true,  // outer alt
                        true}; // loop iter1: front=T → turn(LEFT) → iter2
    sensor.left_seq = {true,   // loop iter1: left=T → fall-through
                       false}; // loop iter2: left=F → turn(LEFT) skipped (dedup) → break

    rvc::AvoidingState state{true, true};
    state.onEnter(controller);

    const auto& d = motor.directions;
    ASSERT_GE(d.size(), 5u);
    EXPECT_EQ(d[0], rvc::Direction::RIGHT);    // executeAvoidance(T,T)→turn(RIGHT)
    EXPECT_EQ(d[1], rvc::Direction::LEFT);     // outer alt: turn(LEFT)
    EXPECT_EQ(d[2], rvc::Direction::BACKWARD); // moveBackward()
    EXPECT_EQ(d[3], rvc::Direction::RIGHT);    // loop iter1: unconditional turn(RIGHT)
    EXPECT_EQ(d[4], rvc::Direction::LEFT);     // loop iter1: front=T → turn(LEFT)
    // iter2: left=F → turn(LEFT) deduplicated; next: enterCleaning → moveForward
    EXPECT_EQ(d[5], rvc::Direction::FORWARD);
}

// onEnter 회피 완료 후 currentState_ 가 CleaningState 인스턴스로 전환되어야 한다.
TEST_F(AvoidingStateTest, OnEnterTransitionsToCleaningStateAfterAvoidance) {
    rvc::AvoidingState state{true, false};
    controller.setState(&state);

    auto* current = controller.getCurrentState();
    ASSERT_NE(current, nullptr);
    EXPECT_NE(dynamic_cast<rvc::CleaningState*>(current), nullptr);
}

// 회피 중 handleDust(true) 는 CleaningManager 캐시를 true 로 갱신한다
TEST_F(AvoidingStateTest, HandleDustTrueUpdatesCleaningManagerCache) {
    rvc::AvoidingState state{false, false};
    state.handleDust(controller, true);

    EXPECT_TRUE(cm.getLatestDustDetected());
}

// 회피 중 handleDust(false) 는 CleaningManager 캐시를 false 로 갱신한다
TEST_F(AvoidingStateTest, HandleDustFalseUpdatesCleaningManagerCache) {
    cm.handleDustDetected(true);
    rvc::AvoidingState state{false, false};
    state.handleDust(controller, false);

    EXPECT_FALSE(cm.getLatestDustDetected());
}

// 청소가 OFF 상태인 회피 중에 handleDust(true) 를 받아도 cleaner 는 켜지지 않는다
TEST_F(AvoidingStateTest, HandleDustDuringAvoidanceDoesNotPowerOnCleaner) {
    rvc::AvoidingState state{false, false};
    state.handleDust(controller, true);

    EXPECT_EQ(cleaner.last, rvc::PowerLevel::OFF);
    EXPECT_EQ(cm.getPowerLevel(), rvc::PowerLevel::OFF);
}

// 회피 중에는 새로 들어온 handleObstacle 이벤트를 무시하므로 모터 호출이 발생하지 않는다
TEST_F(AvoidingStateTest, HandleObstacleIsIgnoredDuringAvoidance) {
    rvc::AvoidingState state{false, false};
    state.handleObstacle(controller, true, true);

    EXPECT_TRUE(motor.directions.empty());
    EXPECT_EQ(sensor.front_reads, 0);
}

// onExit 호출은 부작용 없이 안전하게 종료된다
TEST_F(AvoidingStateTest, OnExitHasNoSideEffect) {
    rvc::AvoidingState state{false, false};
    EXPECT_NO_THROW(state.onExit(controller));
    EXPECT_TRUE(motor.directions.empty());
}

// handlePowerOff 시 모터 정지, 청소 중지, OffState 로의 전이가 모두 발생한다
TEST_F(AvoidingStateTest, HandlePowerOffStopsAndTransitionsToOff) {
    cm.handleDustDetected(true);
    cm.startCleaning();
    motor.directions.clear();

    rvc::AvoidingState state{false, false};
    state.handlePowerOff(controller);

    EXPECT_EQ(motor.last, rvc::Direction::STOP);
    EXPECT_EQ(cm.getPowerLevel(), rvc::PowerLevel::OFF);
    EXPECT_NE(controller.getCurrentState(), nullptr);
    EXPECT_NE(dynamic_cast<rvc::OffState*>(controller.getCurrentState()), nullptr);
}
