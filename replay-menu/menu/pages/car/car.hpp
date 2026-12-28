#pragma once

#include "ol/ol.hpp"

/* A new car or motorcycle with the player at the wheel, for when their own are impounded and they cannot steal one yet.
 * Nothing in the story knows about it. */

extern const ol::Feature carFeature;

extern int32_t carChoice; /* index into carNames */
extern const char *const carNames[];
inline constexpr const ol::OffsetId *carNeeds =
    ol::needs<ol::vehicleNeeds, ol::Person::enterNeeds, ol::natives::pedVehicle>;

void giveCar();
