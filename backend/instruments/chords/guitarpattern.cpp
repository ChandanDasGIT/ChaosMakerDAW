#include "instruments/chords/guitarpattern.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace chords {

namespace {

constexpr double Ring = 64.0;             // beats: a string rings until struck again or damped

bool near(double a, double b) noexcept { return std::abs(a - b) < 1e-9; }

// Where a pulse sits, for the variations' rules.
struct Pulse {
    int pos = 0;                          // in its group, from 0
    int n = 1;                            // pulses in the group
    int group = 0, groups = 1;
    int bar = 0;
    bool onBeat = false;                  // a beat: quarters of x/4, group starts of x/8
    bool compound = false;                // x/8 and finer
    int sinceThumb = 0;                   // finer picking: pulses since the last beat
};

// The strokes, one character each ('-' nothing): D down over every string, d down without the
// two lowest, U up over the top four, u up over the top three, W a wide slow down, R a rake,
// T the thumb (bass and other bass by turns), B the bass, 1 2 3 the third, second and top string.
const char* strum(int variation, const Pulse& p) noexcept
{
    const bool even = p.pos % 2 == 0;
    switch (variation) {
    case 0: return p.compound ? (p.pos == 0 ? "D" : even ? "d" : "U") : p.onBeat ? "D" : "U";
    case 1: {
        const int gap = p.group == 0 ? 1 : 0;                          // D - D U | - U D U
        if (p.pos == gap) return "-";
        return even ? "D" : "U";
    }
    case 2: return p.pos == 0 || p.onBeat ? "D" : "d";
    default: return p.pos == 0 ? "D" : p.pos == p.n - 1 ? "u" : "-";
    }
}

const char* boomChick(int variation, const Pulse& p) noexcept
{
    switch (variation) {
    case 0: return p.compound ? (p.pos == 0 ? "T" : "d") : p.onBeat ? (p.pos == 0 ? "T" : "d") : "-";
    case 1:
        if (p.compound) return p.pos == 0 ? "T" : p.pos == 1 ? "d" : "u";
        return p.onBeat ? (p.pos == 0 ? "T" : "d") : p.pos > 1 ? "u" : "-";
    case 2:
        if (p.compound) return p.pos == 0 ? "T" : p.pos % 2 ? "u" : "d";
        return p.onBeat ? "T" : "u";
    default: return p.pos == 0 ? "T" : "d";
    }
}

const char* ballad(int variation, const Pulse& p) noexcept
{
    switch (variation) {
    case 0: return p.group == 0 && p.pos == 0 ? "W" : "-";
    case 1: return p.pos == 0 ? "W" : "-";
    case 2:
        if (p.pos == 0) return "D";
        if ((p.group > 0 || p.groups == 1) && p.n >= 4) return p.pos == p.n - 2 ? "D" : p.pos == p.n - 1 ? "U" : "-";
        return p.n == 3 && p.pos == 2 ? "u" : "-";                    // x/8: a light up-stroke into the next group
    default:
        if (p.pos == 0) return "R";
        return p.group == p.groups - 1 && p.pos == p.n - 1 ? "u" : "-";
    }
}

const char* travis(int variation, const Pulse& p, int offbeat) noexcept
{
    static constexpr const char* Fingers[4]{"2", "1", "3", "1"};
    const bool beat = p.compound ? p.pos == 0 : p.onBeat;
    switch (variation) {
    case 1:
        if (p.group == 0 && p.pos == 0) return "B3";                   // a pinch on the one
        [[fallthrough]];
    case 0:
    case 3: return beat ? "T" : Fingers[offbeat % 4];
    default: {
        static constexpr const char* Roll[2]{"3", "1"};
        if (beat) return p.pos != 0 || p.group % 2 ? "T2" : "T";     // a pinch on the off-groups' beats
        return Roll[offbeat % 2];
    }
    }
}

// A figure written out for a group of 2, 3, 4, 6, 8 or 12 pulses (the one as long as the group),
// else `cycle`: its first stroke, then the rest over and over. Every group starts it afresh, so
// the figure is the same in every group and every bar.
struct Figure {
    std::array<const char*, 4> written;
    const char* cycle;
};

std::string_view figureAt(const Figure& f, int n, int pos) noexcept
{
    for (const char* w : f.written)
        if (w && int(std::char_traits<char>::length(w)) == n) return {w + pos, 1};
    const int len = int(std::char_traits<char>::length(f.cycle));
    if (pos == 0 || len < 2) return {f.cycle, 1};
    return {f.cycle + 1 + (pos - 1) % (len - 1), 1};
}

// The thumb (p) on each group, the fingers on fixed strings: i (1) the third string from the top
// of the shape, m (2) the second, a (3) the top: G, B and high E on an open shape.
constexpr Figure ArpeggioFigures[Variations]{
    {{"T1", "T12", "T123", "T12312"}, "T123"},          // p-i-m-a
    {{"T2", "T23", "T232", "T12321"}, "T1232"},         // p-m-a-m, p-i-m-a-m-i
    {{"T1", "T13", "T131", "T12131"}, "T1213"},         // p-i-a-i, p-i-m-i-a-i
    {{"T3", "T32", "T321", "T32123"}, "T321"},          // p-a-m-i
};

std::string_view arpeggio(int variation, const Pulse& p) noexcept
{
    return figureAt(ArpeggioFigures[variation], p.n, p.pos);
}

// Rhythm strums: Folk and Reggae on eighths, Pop on sixteenths; c is a short chopped strum.
constexpr Figure RhythmFigures[Variations]{
    {{"DU", "DDU", "D-DU", "D-DUDU"}, "D-DU"},
    {{"D-DU", "D-DUDU", "D-DU-UDU", "D-DU-UDUD-DU"}, "D-DU-UDU"},
    {{"Tc", "T-c", "Tc-c", "Tc-c-c"}, "Tc-"},
    {{nullptr, nullptr, nullptr, nullptr}, "D"},
};

std::string_view rhythm(int variation, const Pulse& p) noexcept
{
    if (variation == 3) return strum(1, p);                            // Shuffle: Calypso, swung
    return figureAt(RhythmFigures[variation], p.n, p.pos);
}

const char* classical(int variation, const Pulse& p) noexcept
{
    static constexpr const char* Up[3]{"1", "2", "3"};
    static constexpr const char* Down[3]{"3", "2", "1"};
    static constexpr const char* Roll[3]{"1", "2", "1"};
    if (p.sinceThumb == 0) return variation == 2 ? "T3" : "T";
    const int k = p.sinceThumb - 1;
    switch (variation) {
    case 0: return Up[k % 3];
    case 1: return Down[k % 3];
    case 2: return Roll[k % 3];
    default: return "3";
    }
}

struct Stroke {
    Kind kind;
    int degree;
    int velocity;
    double spreadMs;
    double length = Ring;
};

bool strokeOf(char c, bool thumbBass, Stroke& out) noexcept
{
    switch (c) {
    case 'D': out = {Kind::StrumDown, 0, 96, 11}; return true;
    case 'd': out = {Kind::StrumDown, 2, 80, 9}; return true;
    case 'U': out = {Kind::StrumUp, 4, 74, 8}; return true;
    case 'u': out = {Kind::StrumUp, 3, 66, 7}; return true;
    case 'W': out = {Kind::StrumDown, 0, 90, 28}; return true;
    case 'R': out = {Kind::StrumDown, 0, 86, 55}; return true;
    case 'c': out = {Kind::StrumDown, 2, 78, 5, 0.2}; return true;   // the hand damps it at once
    // Picked notes are struck harder than a strum's strings: one string carries the sound.
    case 'T': out = {Kind::String, thumbBass ? RoleBass : RoleAltBass, thumbBass ? 100 : 96, 0}; return true;
    case 'B': out = {Kind::String, RoleBass, 100, 0}; return true;
    case '1': out = {Kind::String, RoleThird, 86, 0}; return true;
    case '2': out = {Kind::String, RoleSecond, 88, 0}; return true;
    case '3': out = {Kind::String, RoleTop, 92, 0}; return true;
    default: return false;
    }
}

// Weak pulses a few ms off and a touch softer or louder: the same each time.
constexpr double NudgeMs[6]{3.0, -2.0, 4.0, -3.0, 2.0, -4.0};
constexpr int Jitter[6]{-3, 2, -1, 3, -2, 1};

} // namespace

void buildGuitarPattern(int mode, int variation, int numerator, int denominator, Part part, Pattern& out) noexcept
{
    out.count = 0;
    out.bars = PatternBars;
    out.pedal = false;
    numerator = std::clamp(numerator, 1, 32);
    int den = 4;
    for (int d : {1, 2, 4, 8, 16, 32}) if (d == denominator) den = d;
    out.barBeats = numerator * 4.0 / den;
    if (mode < 1 || mode >= GuitarModes) return;
    variation = std::clamp(variation, 0, Variations - 1);

    std::array<double, 32> groups{};
    const int groupCount = std::max(groupStarts(numerator, den, groups), 1);
    const bool compound = den >= 8;
    const bool fine = mode == 6 || (mode == 7 && variation == 1);   // Classical and Pop in sixteenths
    const double eighth = den <= 8 ? 0.5 : 4.0 / den;
    const double pulse = fine ? eighth / 2 : eighth;
    const bool swing = (mode == 4 || mode == 7) && variation == 3 && !compound;

    const auto accentAt = [&](double beatInBar, bool groupStart) {
        if (near(beatInBar, 0)) return AccentOne;
        if (groupStart) return AccentGroup;
        const auto on = [&](double unit) { return near(std::remainder(beatInBar, unit), 0); };
        if (compound) return on(0.5) ? AccentPulse : AccentSixteenth;
        if (on(1.0)) return AccentBeat;
        return on(0.5) ? AccentOffbeat : AccentSixteenth;
    };

    int weak = 0;
    for (int bar = 0; bar < PatternBars; ++bar) {
        int thumbs = 0, offbeats = 0, sinceThumb = 0;
        for (int g = 0; g < groupCount; ++g) {
            const double start = groups[std::size_t(g)];
            const double end = g + 1 < groupCount ? groups[std::size_t(g + 1)] : out.barBeats;
            const int n = std::max(1, int(std::lround((end - start) / pulse)));
            for (int pos = 0; pos < n; ++pos) {
                const double inBar = start + pos * pulse;
                if (inBar >= out.barBeats - 1e-9) break;
                Pulse p;
                p.pos = pos;
                p.n = n;
                p.group = g;
                p.groups = groupCount;
                p.bar = bar;
                p.compound = compound;
                p.onBeat = compound ? pos == 0 : near(std::remainder(inBar, 1.0), 0);
                if (fine) {
                    const bool thumb = compound ? pos == 0 : p.onBeat;
                    if (thumb) sinceThumb = 0;
                    p.sinceThumb = sinceThumb++;
                }
                std::string_view strokes = "-";
                switch (mode) {
                case 1: strokes = strum(variation, p); break;
                case 2: strokes = boomChick(variation, p); break;
                case 3: strokes = ballad(variation, p); break;
                case 4: strokes = travis(variation, p, offbeats); break;
                case 5: strokes = arpeggio(variation, p); break;
                case 6: strokes = classical(variation, p); break;
                default: strokes = rhythm(variation, p); break;
                }
                const bool beatPulse = compound ? pos == 0 : p.onBeat;
                if (mode == 4 && !beatPulse) ++offbeats;
                bool usedThumb = false;
                for (const char c : strokes) {
                    Stroke s{};
                    if (!strokeOf(c, thumbs % 2 == 0, s)) continue;
                    if (c == 'T') usedThumb = true;
                    const bool thumbString = s.kind == Kind::String && (s.degree == RoleBass || s.degree == RoleAltBass);
                    if (part == Part::Bass) {
                        // The thumb only; a strum's group start gives its bass.
                        if (s.kind != Kind::String) {
                            if (pos != 0) continue;
                            s = {Kind::String, g == 0 ? RoleBass : RoleAltBass, 88, 0};
                        } else if (!thumbString) continue;
                    } else if (part == Part::RightHand) {
                        if (thumbString) continue;
                        if (s.kind == Kind::StrumDown) s.degree = std::max(s.degree, 2);
                    }
                    if (out.count >= MaxSteps) break;
                    PatternStep step;
                    step.beat = bar * out.barBeats + inBar;
                    step.length = s.length;
                    step.kind = s.kind;
                    step.degree = s.degree;
                    step.spreadMs = s.spreadMs;
                    int velocity = s.velocity;                       // the stroke; the meter is in `accent`
                    if (!beatPulse) {
                        if (swing) step.beat += pulse / 3.0;                 // the off-beat late, a triplet feel
                        else step.nudgeMs = NudgeMs[std::size_t(weak % 6)];
                        velocity += Jitter[std::size_t(weak % 6)];
                    }
                    step.velocity = std::clamp(velocity, 1, 127);
                    step.accent = accentAt(inBar, pos == 0);
                    out.steps[std::size_t(out.count++)] = step;
                }
                if (!beatPulse) ++weak;
                if (usedThumb) ++thumbs;
            }
        }
    }
    std::stable_sort(out.steps.begin(), out.steps.begin() + out.count,
                     [](const PatternStep& a, const PatternStep& b) { return a.beat < b.beat; });
}

std::string_view guitarAutoplayName(int mode) noexcept
{
    static constexpr std::string_view Names[GuitarModes]{"Off", "Strum", "Boom-chick", "Ballad", "Travis", "Arpeggio", "Classical", "Rhythm"};
    return mode >= 0 && mode < GuitarModes ? Names[mode] : "";
}

std::string_view guitarAutoplayDescription(int mode) noexcept
{
    static constexpr std::string_view Text[GuitarModes]{
        "Autoplay off: a strip strums its chord once and lets it ring while you hold it",
        "Strummed eighths: down-strokes from the low string, up-strokes on the top strings",
        "The bass note on the beat, then a strum: country and folk",
        "Slow strums that ring: one or two a bar",
        "Travis picking: the thumb alternates bass strings on the beats, the fingers pick between",
        "A picked arpeggio: the thumb on each group, the fingers rising through the chord",
        "Classical sixteenth-note picking, as on a nylon-string guitar",
        "Written-out rhythm strums: folk, pop sixteenths, reggae and shuffle",
    };
    return mode >= 0 && mode < GuitarModes ? Text[mode] : "";
}

std::string_view guitarVariationName(int mode, int variation) noexcept
{
    static constexpr std::string_view Names[GuitarModes - 1][Variations]{
        {"Down-up", "Calypso", "Eighths", "Half-time"},
        {"Boom-chick", "Boom-chicka", "Alternating", "Train"},
        {"Whole", "Halves", "Ballad", "Rake"},
        {"Basic", "Pinch", "Rolling", "Swing"},
        {"Rising", "Up and down", "Folk", "Wide"},
        {"p-i-m-a", "Descending", "Pinch and roll", "Tremolo"},
        {"Folk", "Pop sixteenths", "Reggae", "Shuffle"},
    };
    if (mode < 1 || mode >= GuitarModes || variation < 0 || variation >= Variations) return "";
    return Names[mode - 1][variation];
}

std::string_view guitarVariationDescription(int mode, int variation) noexcept
{
    static constexpr std::string_view Text[GuitarModes - 1][Variations]{
        {"Down on the beats, up between them",
         "Down, down-up, up-down-up: the classic campfire strum",
         "Every eighth a down-stroke, the off-beats lighter: driving rock",
         "One strum on each group, an up-stroke into the next"},
        {"Bass on the group's beat, a strum on the others",
         "Bass, strum and an up-stroke after each strum",
         "The bass on every beat, alternating strings, with up-strokes between",
         "Bass on each group, light strums on every eighth: a train beat"},
        {"One wide, slow strum a bar, left to ring",
         "A wide strum on each group",
         "Down on the one, then down and up into the next group",
         "A slow rake across the strings, a soft up-stroke at the bar's end"},
        {"Thumb on the beats (bass, other bass), fingers on the off-beats",
         "As Basic, with the bass and the top string pinched together on the one",
         "Thumb on the beats, pinched with a finger on the off-groups' beats",
         "As Basic with a swung off-beat, two to one"},
        {"p-i-m-a: the thumb on each group, then the G, B and high E strings rising",
         "p-m-a-m (p-i-m-a-m-i in 3/4): up to the top string and back down",
         "p-i-a-i (p-i-m-i-a-i in 3/4): a folk ballad pattern",
         "p-a-m-i: the thumb, then the top string first, falling"},
        {"Sixteenths: thumb on the beat, then i, m, a rising",
         "Sixteenths: thumb on the beat, then a, m, i falling",
         "The thumb and the top string together, then i-m-i",
         "Thumb on the beat, then the top string three times: classical tremolo"},
        {"D-DU on every group (D-DU-DU in 3/4): the folk strum",
         "D-DU-UDU in sixteenths on every group: busy pop strumming",
         "The bass on each group, short chopped strums on the off-beats",
         "D-DU-UDU with a swung off-beat, two to one"},
    };
    if (mode < 1 || mode >= GuitarModes || variation < 0 || variation >= Variations) return "";
    return Text[mode - 1][variation];
}

} // namespace chords
