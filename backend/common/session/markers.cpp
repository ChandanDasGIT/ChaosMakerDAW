#include "common/session/markers.h"
#include "common/namedialog.h"

#include <algorithm>
#include <cmath>

namespace markers {
namespace {

bool validBeat(double beat) { return std::isfinite(beat) && beat >= 0.0 && beat <= MaxBeat; }

void sort(List& list)
{
    std::stable_sort(list.markers.begin(), list.markers.end(), [](const Marker& a, const Marker& b) { return a.beat < b.beat; });
    std::stable_sort(list.regions.begin(), list.regions.end(), [](const Region& a, const Region& b) { return a.startBeat < b.startBeat; });
}

Marker* marker(List& list, int id)
{
    const auto it = std::find_if(list.markers.begin(), list.markers.end(), [&](const Marker& m) { return m.id == id; });
    return it == list.markers.end() ? nullptr : &*it;
}

Region* region(List& list, int id)
{
    const auto it = std::find_if(list.regions.begin(), list.regions.end(), [&](const Region& r) { return r.id == id; });
    return it == list.regions.end() ? nullptr : &*it;
}

} // namespace

std::optional<int> addMarker(List& list, double beat)
{
    if (!validBeat(beat) || list.markers.size() >= MaxCount) return std::nullopt;
    const int id = list.nextId++;
    list.markers.push_back({id, beat, "Marker " + std::to_string(list.markerNumber++)});
    sort(list);
    return id;
}

std::optional<int> addRegion(List& list, double startBeat, double endBeat)
{
    if (!validBeat(startBeat) || !validBeat(endBeat) || endBeat <= startBeat || list.regions.size() >= MaxCount) return std::nullopt;
    const int id = list.nextId++;
    list.regions.push_back({id, startBeat, endBeat, "Region " + std::to_string(list.regionNumber++)});
    sort(list);
    return id;
}

bool move(List& list, int id, double beat)
{
    if (!validBeat(beat)) return false;
    if (auto* m = marker(list, id)) {
        m->beat = beat;
    } else if (auto* r = region(list, id)) {
        const double length = r->endBeat - r->startBeat;
        if (!validBeat(beat + length)) return false;
        r->startBeat = beat;
        r->endBeat = beat + length;
    } else {
        return false;
    }
    sort(list);
    return true;
}

bool rename(List& list, int id, std::string_view name)
{
    auto clean = namedialog::trimmed(name);
    if (clean.empty()) return false;
    if (clean.size() > MaxNameLength) clean.resize(MaxNameLength);
    if (auto* m = marker(list, id)) { m->name = std::move(clean); return true; }
    if (auto* r = region(list, id)) { r->name = std::move(clean); return true; }
    return false;
}

bool remove(List& list, int id)
{
    const auto markerCount = list.markers.size(), regionCount = list.regions.size();
    std::erase_if(list.markers, [&](const Marker& m) { return m.id == id; });
    std::erase_if(list.regions, [&](const Region& r) { return r.id == id; });
    return list.markers.size() != markerCount || list.regions.size() != regionCount;
}

const Marker* findMarker(const List& list, int id)
{
    for (const auto& m : list.markers) if (m.id == id) return &m;
    return nullptr;
}

const Region* findRegion(const List& list, int id)
{
    for (const auto& r : list.regions) if (r.id == id) return &r;
    return nullptr;
}

} // namespace markers
