#include "Model.h"
#include <cmath>

namespace daw {

void Project::normalise() {
    for (auto& t : tracks)
        t.clipSlots.resize(scenes.size());
}

void Project::addTrack(Track t) {
    t.clipSlots.resize(scenes.size());
    tracks.push_back(std::move(t));
}

void Project::addScene(std::string name) {
    scenes.push_back({std::move(name)});
    normalise();
}

double nextLaunchBeat(double launchBeat, double quantiseBeats) {
    if (quantiseBeats <= 0.0)
        return launchBeat;
    double q = std::ceil(launchBeat / quantiseBeats - 1e-9) * quantiseBeats;
    // Pressing exactly on a boundary launches on that boundary.
    return q < launchBeat ? q + quantiseBeats : q;
}

} // namespace daw
