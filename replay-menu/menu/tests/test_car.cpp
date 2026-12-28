#include "check.hpp"
#include "core/spawn_abi.hpp"
#include "fake_entities.hpp"
#include "recorded.hpp"

#include "ol/ol.hpp"

#include <cstring>

using namespace ol;

namespace {

using Entities = test::FakeEntities<2>;
using ModelRequest = test::Recorded<natives::modelRequest>;
using ModelLoaded = test::Recorded<natives::modelLoaded>;
using ModelRelease = test::Recorded<natives::modelRelease>;
using Into = test::Recorded<natives::pedIntoVehicle>;
using SetFlag = test::Recorded<natives::pedSetFlag>;
using InVehicle = test::Recorded<natives::pedVehicle>;
using Keep = test::Recorded<natives::entityKeep>;
using OnGround = test::Recorded<natives::vehicleOnGround>;

constexpr auto sanchez = static_cast<uint64_t>(VehicleModel::Sanchez);
constexpr auto fourDoors = static_cast<uint64_t>(VehicleModel::Buffalo19);
constexpr size_t archetypeField = 0x20;
constexpr size_t idField = 0x9c;

alignas(8) uint8_t archetype[0x80];
uint64_t asked;
int32_t requests;
int32_t gameAnswer;

int32_t createVehicle(const detail::VehicleOptions *request, const void * /*extras*/, detail::VehicleAnswer *answer) {
    std::memcpy(&asked, request, sizeof asked);
    requests++;
    *answer = static_cast<detail::VehicleAnswer>(gameAnswer);
    return gameAnswer == 5 ? 9 : -1;
}

void putCar(uint64_t model) {
    const void *const type = archetype;
    std::memcpy(archetype + 0x60, &model, sizeof model);
    Entities::set(1, archetypeField, type);
    Entities::set(1, idField, 9);
}

void start() {
    test::start();
    requests = 0;
    gameAnswer = 5;
    ModelRequest::use();
    ModelLoaded::use();
    ModelRelease::use();
    Into::use();
    SetFlag::use();
    InVehicle::use();
    Keep::use();
    OnGround::use();
    Entities::use(EntityKind::Vehicle);
    test::put(addresses::vehicleCreate, createVehicle);
    test::put(values::entityArchetype, archetypeField);
    test::put(values::entityId, idField);
    test::put(values::archetypeModel, 0x60);
    test::putRest(needs<vehicleNeeds, Person::enterNeeds>);
    ModelLoaded::result = 1;
    test::frames(3);
    test::press(buttons::l1 | buttons::r3);
}

} // namespace

TEST(givesACarAndPutsThePlayerInIt) {
    start();
    CHECK(test::choose("Give me a car"));
    test::frames(5);
    CHECK_EQUAL(requests, 1);
    CHECK_EQUAL(asked, fourDoors);
    CHECK_EQUAL(Into::count, 0);
    putCar(fourDoors);
    test::frames(5);
    CHECK_EQUAL(Into::count, 1);
    CHECK_EQUAL(Into::args[4].i, seats::driver);
    CHECK_EQUAL(test::game.help, "Your car is ready.");
}

TEST(givesTheOneThatWasPicked) {
    start();
    CHECK(test::select("Give me a car"));
    test::press(buttons::padLeft); /* from the first to the last */
    CHECK(test::shows("Motorcycle"));
    test::press(buttons::cross);
    test::frames(5);
    CHECK_EQUAL(asked, sanchez);
}

TEST(saysWhenTheGameMakesNone) {
    start();
    gameAnswer = 0;
    CHECK(test::choose("Give me a car"));
    test::frames(5);
    CHECK_EQUAL(Into::count, 0);
    CHECK(test::game.help.find("did not make") != std::string::npos);
}
