#include "instruments/chords/guitarvoicer.h"

#include <algorithm>
#include <cmath>

namespace chords::guitar {

namespace {

struct Zone {
    int firstString, lastString;          // the strings the zone may use
    int lowestFret, highestFret;          // fretted notes; open strings separately
    bool open;                            // open strings allowed
    double centre, centreWeight;          // where the hand likes to be
    bool rootBass;                        // the bass note must be at the bottom
    bool topString;                       // a strum should ring the zone's top string
};

constexpr Zone Zones[3]{
    {0, 4, 1, 7, true, 1.0, 1.0, true, false},
    {0, 5, 1, 7, true, 1.0, 1.0, true, true},
    {2, 5, 4, 12, false, 7.0, 0.6, false, false},
};

constexpr int MinStrings = 3;
constexpr int MaxSpan = 3;                // highest fretted minus lowest fretted

int pitchClass(int key) noexcept { return ((key % 12) + 12) % 12; }

struct Search {
    const Zone* zone = nullptr;
    std::array<int, 4> tones{};
    int toneCount = 0;
    int bass = -1;
    const Shape* previous = nullptr;
    Shape current, best;
    double bestCost = 1e18;

    bool isTone(int pc) const noexcept
    {
        for (int i = 0; i < toneCount; ++i) if (tones[std::size_t(i)] == pc) return true;
        return false;
    }

    void consider() noexcept
    {
        Shape& s = current;
        int lo = -1, hi = -1, count = 0, fretted = 0, opens = 0, minFret = 99;
        for (int i = 0; i < Strings; ++i) {
            const int f = s.frets[std::size_t(i)];
            if (f < 0) continue;
            if (lo < 0) lo = i;
            hi = i;
            ++count;
            if (f == 0) ++opens;
            else { ++fretted; minFret = std::min(minFret, f); }
        }
        if (count < MinStrings || hi - lo + 1 != count) return;          // next to each other
        // Every tone sounds (a four-note chord may leave out its fifth), no note twice.
        bool fifthLeftOut = false;
        for (int t = 0; t < toneCount; ++t) {
            bool found = false;
            for (int i = lo; i <= hi; ++i) if (pitchClass(s.key(i)) == tones[std::size_t(t)]) found = true;
            if (found) continue;
            if (toneCount == 4 && t == 2) { fifthLeftOut = true; continue; }
            return;
        }
        for (int i = lo; i <= hi; ++i)
            for (int j = i + 1; j <= hi; ++j) if (s.key(i) == s.key(j)) return;
        const bool bassAtBottom = pitchClass(s.key(lo)) == bass;
        if (zone->rootBass && !bassAtBottom) return;
        // Four fingers, or a barre across the lowest and highest strings played with no open string.
        bool barre = false;
        if (fretted > 4) {
            int atMin = 0;
            for (int i = lo; i <= hi; ++i) if (s.frets[std::size_t(i)] == minFret) ++atMin;
            if (opens > 0 || s.frets[std::size_t(lo)] != minFret || s.frets[std::size_t(hi)] != minFret) return;
            if (fretted - atMin + 1 > 4) return;
            barre = true;
        }
        const int position = fretted > 0 ? minFret : 0;
        double cost = zone->centreWeight * std::abs(position - zone->centre) - 1.2 * count;
        if (zone->open) cost -= 0.4 * opens;
        if (barre) cost += 2.0;
        if (fifthLeftOut) cost += 0.8;
        if (!bassAtBottom) cost += 2.0;
        if (zone->topString && hi != zone->lastString) cost += 1.5;
        if (previous && previous->valid()) {
            for (int i = 0; i < Strings; ++i) {
                const int a = s.key(i), b = previous->key(i);
                if (a >= 0 && b >= 0) cost += 0.15 * std::abs(a - b);
                else if ((a >= 0) != (b >= 0)) cost += 0.4;
            }
        }
        if (cost < bestCost - 1e-9) {
            bestCost = cost;
            best = s;
            best.count = count;
        }
    }

    void walk(int string, int minFret, int maxFret) noexcept
    {
        if (string == Strings) { consider(); return; }
        current.frets[std::size_t(string)] = -1;
        walk(string + 1, minFret, maxFret);
        if (string < zone->firstString || string > zone->lastString) return;
        const int open = OpenKeys[std::size_t(string)];
        if (zone->open && isTone(pitchClass(open))) {
            current.frets[std::size_t(string)] = 0;
            walk(string + 1, minFret, maxFret);
        }
        for (int f = zone->lowestFret; f <= zone->highestFret; ++f) {
            if (!isTone(pitchClass(open + f))) continue;
            const int lo = std::min(minFret, f), hi = std::max(maxFret, f);
            if (hi - lo > MaxSpan) continue;
            current.frets[std::size_t(string)] = f;
            walk(string + 1, lo, hi);
        }
        current.frets[std::size_t(string)] = -1;
    }
};

} // namespace

int Shape::key(int string) const noexcept
{
    if (string < 0 || string >= Strings) return -1;
    const int f = frets[std::size_t(string)];
    return f < 0 ? -1 : OpenKeys[std::size_t(string)] + f;
}

int Shape::lowest() const noexcept
{
    for (int i = 0; i < Strings; ++i) if (frets[std::size_t(i)] >= 0) return i;
    return -1;
}

int Shape::highest() const noexcept
{
    for (int i = Strings - 1; i >= 0; --i) if (frets[std::size_t(i)] >= 0) return i;
    return -1;
}

Shape shapeFor(std::span<const int> tones, int bass, int zone, const Shape& previous) noexcept
{
    Search search;
    search.zone = &Zones[std::clamp(zone, 0, 2)];
    search.toneCount = int(std::min<std::size_t>(tones.size(), 4));
    for (int i = 0; i < search.toneCount; ++i) search.tones[std::size_t(i)] = pitchClass(tones[std::size_t(i)]);
    if (search.toneCount == 0) return {};
    search.bass = bass >= 0 ? pitchClass(bass) : search.tones[0];
    if (!search.isTone(search.bass)) {
        // A slash bass outside the chord: it is a tone too, at the bottom.
        if (search.toneCount < 4) search.tones[std::size_t(search.toneCount++)] = search.bass;
        else search.bass = search.tones[0];
    }
    search.previous = &previous;
    search.walk(0, 99, -99);
    // A chord the zone's strings cannot hold (rare: a few in Low) takes the middle zone's shape.
    if (search.bestCost > 1e17 && zone != 1) return shapeFor(tones, bass, 1, previous);
    return search.bestCost < 1e17 ? search.best : Shape{};
}

std::string tab(const Shape& shape)
{
    std::string out;
    for (int f : shape.frets) {
        if (f < 0) out += 'x';
        else if (f < 10) out += char('0' + f);
        else out += '(' + std::to_string(f) + ')';
    }
    return out;
}

} // namespace chords::guitar
