#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Markers (a named place in the song) and regions (a named stretch of it), in project beats,
// so they stay with the music when the tempo changes. Regions are what the export queue renders.
namespace markers {

struct Marker {
    int id = 0;
    double beat = 0.0;
    std::string name;
    bool operator==(const Marker&) const = default;
};

struct Region {
    int id = 0;
    double startBeat = 0.0, endBeat = 0.0;
    std::string name;
    bool operator==(const Region&) const = default;
};

// Every marker and region of a project, each list in time order. Ids are shared by both kinds.
struct List {
    std::vector<Marker> markers;
    std::vector<Region> regions;
    int nextId = 1;
    int markerNumber = 1;   // the next default name: "Marker 3", "Region 2"
    int regionNumber = 1;
    bool operator==(const List&) const = default;
};

inline constexpr double MaxBeat = 1e6;
inline constexpr std::size_t MaxNameLength = 80;
inline constexpr std::size_t MaxCount = 1000;   // of each kind

// Each returns the new or changed item's id, or nothing when refused: a beat that is not a
// number, below 0 or past MaxBeat; a region that is empty; an unknown id; too many items.
std::optional<int> addMarker(List& list, double beat);
std::optional<int> addRegion(List& list, double startBeat, double endBeat);
bool move(List& list, int id, double beat);   // a region keeps its length
// The name trimmed and cut to MaxNameLength; refused when empty.
bool rename(List& list, int id, std::string_view name);
bool remove(List& list, int id);

// Whether letting go of a mark after moving it this many pixels moves it (a drag) rather than
// going to it (a click).
inline constexpr double DragPixels = 3.0;
inline bool isDrag(double movedPixels) { return !(std::abs(movedPixels) < DragPixels); }

const Marker* findMarker(const List& list, int id);
const Region* findRegion(const List& list, int id);

} // namespace markers
