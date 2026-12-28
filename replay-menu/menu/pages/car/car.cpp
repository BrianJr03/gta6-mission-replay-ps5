#include "car/car.hpp"

#include "replay/replay.hpp"

using namespace ol;

namespace {

/* In the order of carNames. */
constexpr VehicleModel models[] = {
    VehicleModel::Buffalo19, VehicleModel::Granger, VehicleModel::Mesa, VehicleModel::Sanchez,
};

constexpr float ahead = 5.0F; /* m */

void sitIn(const Vehicle &car, VehicleResult result) {
    if (result == VehicleResult::Made) {
        Player::current().enter(car);
        say("Your car is ready.");
    } else {
        say("The game did not make the car now. Try again from an open spot.");
    }
}

constexpr Setting settings[] = {
    {"car_choice", carChoice, carNames, 0},
};

} // namespace

int32_t carChoice;
const char *const carNames[] = {"Four doors", "Large SUV", "Off-road", "Motorcycle", nullptr};
static_assert(count(carNames) == count(models) + 1, "every car needs a name");

void giveCar() {
    const Player player = Player::current();
    if (player.vehicle()) {
        say("You are in a vehicle already.");
        return;
    }
    const VehicleRequest request = {
        .model = models[carChoice],
        .position = player.position() + (player.forward() * ahead),
        .forward = player.forward(),
    };
    say(requestVehicle(request, sitIn) ? "Getting a car." : "Still getting the car you asked for before.");
}

const Feature carFeature = {.settings = settings};
