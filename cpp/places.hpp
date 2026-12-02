// Worldwide place search (Open-Meteo geocoder; its ids are the GeoNames ids BBC Weather uses).
#pragma once
#include "common.hpp"

struct Found { std::string name, label, region; long long id; double lat, lon; };

std::vector<Found> searchPlaces(const std::string &text);   // throws std::runtime_error
// Saves the place (reusing it if already known), makes it active and returns its name.
std::string addPlace(Config &cfg, const Found &place);
