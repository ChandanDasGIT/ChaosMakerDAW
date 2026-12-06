#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// All time conversion happens here. Beats are quarter notes. The song starts with the base tempo
// and meter (set()); tempo and meter changes (setChanges()) each start on a bar line and hold
// until the next one: instant jumps, no ramps. Bars are counted from 0 here.
//
// Copies allocate (the changes are a vector): copy on the control thread; the audio thread only
// reads a snapshot's map.
class TempoMap {
public:
    struct Change {
        int bar = 1;                 // the first bar it applies to, 1 or later
        double bpm = 120.0;
        int numerator = 4;
        int denominator = 4;
        friend bool operator==(const Change&, const Change&) = default;
    };

    // What a change may be: from bar FirstChangeBar on (bar 0 is the base), MinBpm to MaxBpm,
    // up to MaxNumerator beats of a whole, half, quarter ... 32nd note.
    static constexpr int FirstChangeBar = 1;
    static constexpr double MinBpm = 1.0, MaxBpm = 2000.0;
    static constexpr int MaxNumerator = 64, MaxDenominator = 32;
    // "" when the change is allowed; otherwise what is wrong with it, for the user.
    static std::string problemWith(const Change& change);
    // The bar a change made at `beat` would start on: the bar it is in, never before
    // FirstChangeBar.
    int changeBarAt(double beat) const noexcept;
    // For editing the change on `bar`: that change, or (none there) what holds on that bar.
    Change changeOn(int bar) const noexcept;
    bool hasChangeOn(int bar) const noexcept;
    // The start of the bar a beat is in.
    double barStartAt(double beat) const noexcept { return beatAtBar(std::floor(barAt(beat) + 1e-9)); }

    void set(double bpm, int numerator, int denominator, double sampleRate) noexcept;
    // This map's changes under another base tempo, meter and rate (the transport's live ones).
    TempoMap withBase(double bpm, int numerator, int denominator, double sampleRate) const
    {
        TempoMap map = *this;
        map.set(bpm, numerator, denominator, sampleRate);
        return map;
    }
    // Sorted by bar; a change on bar 0 or below, a repeated bar or bad values are left out.
    // False when something was left out (what remains is still set).
    bool setChanges(std::vector<Change> changes);
    const std::vector<Change>& changes() const noexcept { return m_changes; }
    bool hasChanges() const noexcept { return !m_changes.empty(); }

    double beatAt(std::int64_t sample) const noexcept { return beatAtSample(double(sample)); }
    double beatAtSample(double sample) const noexcept;
    std::int64_t sampleAt(double beat) const noexcept;
    double exactSampleAt(double beat) const noexcept;
    // Spans that start somewhere: the beats from one sample to another, and the samples that
    // `beats` beats take from a sample on.
    double beatsBetween(double fromSample, double toSample) const noexcept { return beatAtSample(toSample) - beatAtSample(fromSample); }
    double samplesFor(double fromSample, double beats) const noexcept { return exactSampleAt(beatAtSample(fromSample) + beats) - fromSample; }

    // The base tempo and meter (bar 0).
    double beatsPerBar() const noexcept { return m_numerator * 4.0 / m_denominator; }
    double beatUnit() const noexcept { return 4.0 / m_denominator; }
    double sampleRate() const noexcept { return m_sampleRate; }
    double bpm() const noexcept { return m_bpm; }
    int numerator() const noexcept { return m_numerator; }
    int denominator() const noexcept { return m_denominator; }

    // What holds at a beat (before 0: the base).
    struct Section {
        int bar = 0;
        double beat = 0.0;           // where it starts
        double sample = 0.0;
        double bpm = 120.0;
        int numerator = 4;
        int denominator = 4;
        double beatsPerBar() const noexcept { return numerator * 4.0 / denominator; }
        double beatUnit() const noexcept { return 4.0 / denominator; }
    };
    const Section& sectionAt(double beat) const noexcept;
    const Section& sectionAtBar(int bar) const noexcept;
    const std::vector<Section>& sections() const noexcept { return m_sections; }
    double bpmAt(double beat) const noexcept { return sectionAt(beat).bpm; }
    double beatsPerBarAt(double beat) const noexcept { return sectionAt(beat).beatsPerBar(); }
    double beatUnitAt(double beat) const noexcept { return sectionAt(beat).beatUnit(); }

    // Bars: barAt(beat) is the bar a beat is in, with the fraction through it (bar 2.5 is half
    // way through the third bar); beatAtBar is the other way round.
    double barAt(double beat) const noexcept;
    double beatAtBar(double bar) const noexcept;
    // Whole bars from `beat` to the next bar line at or after it.
    double nextBarLine(double beat) const noexcept;

private:
    void rebuild();

    double m_bpm = 120.0;
    int m_numerator = 4;
    int m_denominator = 4;
    double m_sampleRate = 48000.0;
    std::vector<Change> m_changes;
    std::vector<Section> m_sections{Section{}};      // never empty; [0] is the base
};
