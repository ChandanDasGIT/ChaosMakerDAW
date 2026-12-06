#include "common/transport/tempomap.h"

#include <algorithm>
#include <cmath>

std::string TempoMap::problemWith(const Change& c)
{
    if (c.bar < FirstChangeBar) return "A change starts on bar " + std::to_string(FirstChangeBar + 1) + " or later.";
    if (!std::isfinite(c.bpm) || c.bpm < MinBpm || c.bpm > MaxBpm) return "The tempo must be 1 to 2000 BPM.";
    const int d = c.denominator;
    if (c.numerator < 1 || c.numerator > MaxNumerator || !(d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32))
        return "The time signature must be 1 to 64 beats over 1, 2, 4, 8, 16 or 32 (like 3/4, 6/8 or 7/8).";
    return {};
}

int TempoMap::changeBarAt(double beat) const noexcept
{
    const double bar = std::floor(barAt(std::max(0.0, beat)) + 1e-9);
    return std::max(FirstChangeBar, int(bar));
}

bool TempoMap::hasChangeOn(int bar) const noexcept
{
    for (const auto& c : m_changes) if (c.bar == bar) return true;
    return false;
}

TempoMap::Change TempoMap::changeOn(int bar) const noexcept
{
    for (const auto& c : m_changes) if (c.bar == bar) return c;
    const auto& s = sectionAtBar(bar);
    return {bar, s.bpm, s.numerator, s.denominator};
}

void TempoMap::set(double bpm, int numerator, int denominator, double sampleRate) noexcept
{
    m_bpm = bpm;
    m_numerator = numerator;
    m_denominator = denominator;
    m_sampleRate = sampleRate;
    rebuild();
}

bool TempoMap::setChanges(std::vector<Change> changes)
{
    std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.bar < b.bar; });
    std::vector<Change> kept;
    for (const auto& c : changes) {
        if (!problemWith(c).empty()) continue;
        if (!kept.empty() && kept.back().bar == c.bar) continue;
        kept.push_back(c);
    }
    const bool all = kept.size() == changes.size();
    m_changes = std::move(kept);
    rebuild();
    return all;
}

void TempoMap::rebuild()
{
    m_sections.assign(1, Section{0, 0.0, 0.0, m_bpm, m_numerator, m_denominator});
    for (const auto& c : m_changes) {
        const Section& last = m_sections.back();
        Section next;
        next.bar = c.bar;
        next.beat = last.beat + double(c.bar - last.bar) * last.beatsPerBar();
        next.sample = last.sample + (next.beat - last.beat) * 60.0 * m_sampleRate / last.bpm;
        next.bpm = c.bpm;
        next.numerator = c.numerator;
        next.denominator = c.denominator;
        m_sections.push_back(next);
    }
}

const TempoMap::Section& TempoMap::sectionAt(double beat) const noexcept
{
    if (m_sections.size() == 1 || !(beat >= m_sections[1].beat)) return m_sections.front();
    const auto it = std::upper_bound(m_sections.begin(), m_sections.end(), beat,
                                     [](double b, const Section& s) { return b < s.beat; });
    return *(it - 1);
}

const TempoMap::Section& TempoMap::sectionAtBar(int bar) const noexcept
{
    const auto it = std::upper_bound(m_sections.begin(), m_sections.end(), bar,
                                     [](int b, const Section& s) { return b < s.bar; });
    return it == m_sections.begin() ? m_sections.front() : *(it - 1);
}

double TempoMap::beatAtSample(double sample) const noexcept
{
    const Section* s = &m_sections.front();
    if (m_sections.size() > 1 && sample >= m_sections[1].sample) {
        const auto it = std::upper_bound(m_sections.begin(), m_sections.end(), sample,
                                         [](double v, const Section& x) { return v < x.sample; });
        s = &*(it - 1);
    }
    return s->beat + (sample - s->sample) * s->bpm / (60.0 * m_sampleRate);
}

double TempoMap::exactSampleAt(double beat) const noexcept
{
    const Section& s = sectionAt(beat);
    return s.sample + (beat - s.beat) * 60.0 * m_sampleRate / s.bpm;
}

std::int64_t TempoMap::sampleAt(double beat) const noexcept { return std::llround(exactSampleAt(beat)); }

double TempoMap::barAt(double beat) const noexcept
{
    const Section& s = sectionAt(beat);
    return double(s.bar) + (beat - s.beat) / s.beatsPerBar();
}

double TempoMap::beatAtBar(double bar) const noexcept
{
    const Section& s = sectionAtBar(int(std::floor(bar)));
    return s.beat + (bar - double(s.bar)) * s.beatsPerBar();
}

double TempoMap::nextBarLine(double beat) const noexcept
{
    const double bar = barAt(beat);
    const double whole = std::round(bar);
    return beatAtBar(std::abs(bar - whole) < 1e-9 ? whole : std::ceil(bar));
}
