#include "rvc/avoiding_state.hpp"

#include "rvc/cleaning_manager.hpp"
#include "rvc/i_obstacle_sensor.hpp"
#include "rvc/movement_manager.hpp"
#include "rvc/rvc_controller.hpp"

namespace rvc {

AvoidingState::AvoidingState(bool front, bool left) : front_{front}, left_{left} {
}

void AvoidingState::onEnter(RVCController& ctx) {
    MovementManager* mm = ctx.getMovementManager();
    if (mm == nullptr) {
        return;
    }
    IObstacleSensor* sensor = ctx.getObstacleSensor();
    if (sensor == nullptr) {
        return;
    }

    mm->executeAvoidance(front_, left_);

    bool currentFront = sensor->isFrontDetected();

    if (currentFront) {
        mm->turn(Direction::LEFT);
        mm->moveBackward();

        while (true) {
            const bool currentLeft = sensor->isLeftDetected();
            if (!currentLeft) {
                mm->turn(Direction::LEFT);
                break;
            }
            mm->turn(Direction::RIGHT);
            currentFront = sensor->isFrontDetected();
            if (currentFront) {
                mm->turn(Direction::LEFT);
            } else {
                break;
            }
        }
    }

    ctx.enterCleaning();
}

void AvoidingState::onExit(RVCController& /*ctx*/) {
}

void AvoidingState::handleObstacle(RVCController& /*ctx*/, bool /*front*/, bool /*left*/) {
}

void AvoidingState::handleDust(RVCController& ctx, bool detected) {
    CleaningManager* cm = ctx.getCleaningManager();
    if (cm != nullptr) {
        cm->handleDustDetected(detected);
    }
}

void AvoidingState::handlePowerOff(RVCController& ctx) {
    MovementManager* mm = ctx.getMovementManager();
    if (mm != nullptr) {
        mm->stop();
    }

    CleaningManager* cm = ctx.getCleaningManager();
    if (cm != nullptr) {
        cm->stopCleaning();
    }

    ctx.enterOff();
}

} // namespace rvc
