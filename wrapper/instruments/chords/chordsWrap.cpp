#include "chordsWrap.h"
#include "wrapper/topBar/appSettings/appSettingsWrap.h"
#include "wrapper/common/engine/engineController.h"
#include "wrapper/common/trackListModelWrap.h"
#include "common/engine/audioengine.h"

#include <QVariantMap>

namespace page = chords::page;

namespace {

QString text(const std::string& v) { return QString::fromStdString(v); }

QStringList textList(const std::vector<std::string>& list)
{
    QStringList out;
    for (const auto& v : list) out << text(v);
    return out;
}

QVariantMap entryMap(const page::Entry& e)
{
    return {{QStringLiteral("index"), e.index}, {QStringLiteral("mode"), e.mode}, {QStringLiteral("variation"), e.variation},
            {QStringLiteral("style"), text(e.style)}, {QStringLiteral("name"), text(e.name)},
            {QStringLiteral("title"), text(e.title)}, {QStringLiteral("description"), text(e.description)}};
}

} // namespace

ChordsWrap::ChordsWrap(QObject* parent)
    : QObject(parent)
{
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, &ChordsWrap::pollActive);
    connect(this, &ChordsWrap::settingsChanged, this, &ChordsWrap::zoneShapesChanged);
    connect(this, &ChordsWrap::activeChanged, this, &ChordsWrap::zoneShapesChanged);
}

QObject* ChordsWrap::trackModel() const { return m_trackModel; }

void ChordsWrap::setTrackModel(QObject* model)
{
    auto* tracks = qobject_cast<TrackListModelWrap*>(model);
    if (tracks == m_trackModel) return;
    if (m_trackModel) disconnect(m_trackModel, nullptr, this, nullptr);
    m_trackModel = tracks;
    if (m_trackModel) {
        connect(m_trackModel, &TrackListModelWrap::chordsChanged, this, [this](int id) { if (id == m_trackId) reload(); });
        // Loading a project or bringing a track back replaces the settings without a signal.
        connect(m_trackModel, &TrackListModelWrap::modelReset, this, &ChordsWrap::reload);
    }
    emit trackModelChanged();
    reload();
}

ChordsWrap::~ChordsWrap()
{
    tellPageOpen(false);
}

void ChordsWrap::tellPageOpen(bool open) const
{
    if (auto* engine = m_engine ? m_engine->engine() : nullptr) engine->setOpenPage(m_trackId, open);
}

void ChordsWrap::setTrackId(int id)
{
    if (id == m_trackId) return;
    send(m_presses.releaseAll());                         // let go on the old track
    tellPageOpen(false);
    m_trackId = id;
    tellPageOpen(m_watch);
    emit trackIdChanged();
    reload();
}

QObject* ChordsWrap::engine() const { return m_engine; }

void ChordsWrap::setEngine(QObject* engine)
{
    auto* controller = qobject_cast<EngineController*>(engine);
    if (controller == m_engine) return;
    tellPageOpen(false);
    m_engine = controller;
    tellPageOpen(m_watch);
    emit engineChanged();
}

void ChordsWrap::setWatchActive(bool watch)
{
    if (watch == m_watch) return;
    m_watch = watch;
    tellPageOpen(watch);
    if (m_watch) { m_timer.start(); pollActive(); }
    else m_timer.stop();
    emit watchActiveChanged();
}

bool ChordsWrap::valid() const
{
    return m_trackModel && m_trackModel->chords(m_trackId) != nullptr;
}

void ChordsWrap::reload()
{
    const auto* stored = m_trackModel ? m_trackModel->chords(m_trackId) : nullptr;
    m_s = stored ? *stored : chords::Settings{};
    emit settingsChanged();
}

bool ChordsWrap::commit(const std::optional<chords::Settings>& settings)
{
    if (!valid() || !settings) return false;
    m_trackModel->setChords(m_trackId, *settings);
    reload();
    return true;
}

void ChordsWrap::send(const std::vector<page::LiveNote>& notes)
{
    if (!m_engine) return;
    for (const auto& n : notes) {
        if (n.velocity > 0) m_engine->sendLiveNoteOn(m_trackId, n.key, n.velocity);
        else m_engine->sendLiveNoteOff(m_trackId, n.key);
    }
}

void ChordsWrap::clearError()
{
    if (!m_lastError.isEmpty()) { m_lastError.clear(); emit lastErrorChanged(); }
}

void ChordsWrap::fail(const QString& message)
{
    m_lastError = message;
    emit lastErrorChanged();
}

QStringList ChordsWrap::chords() const
{
    QStringList out;
    for (const auto& c : m_s.chords) out << QString::fromStdString(c);
    return out;
}

int ChordsWrap::autoplay() const { return page::autoplay(m_s); }
int ChordsWrap::variation() const { return page::variation(m_s); }
bool ChordsWrap::guitar() const { return page::isGuitar(m_s); }
int ChordsWrap::autoplayChoice() const { return page::autoplayChoice(m_s); }

void ChordsWrap::setAutoplay(int mode) { commit(page::withAutoplay(m_s, mode)); }
void ChordsWrap::setAutoplayChoice(int index) { commit(page::withAutoplayChoice(m_s, index)); }

void ChordsWrap::setInstrument(int instrument)
{
    const auto next = page::withInstrument(m_s, instrument);
    if (next) send(m_presses.releaseAll());               // let go first
    commit(next);
}

QStringList ChordsWrap::instrumentNames() const { return textList(page::instrumentNames()); }
void ChordsWrap::setFixedClickVelocity(bool fixed) { commit(page::withFixedClickVelocity(m_s, fixed)); }
void ChordsWrap::setDynamics(int dynamics) { commit(page::withDynamics(m_s, dynamics)); }
void ChordsWrap::setBassWithChords(bool on) { commit(page::withBassWithChords(m_s, on)); }

QString ChordsWrap::keyName() const { return QString::fromStdString(chords::keyName(m_s.key)); }

QStringList ChordsWrap::tonicNames() const
{
    QStringList out;
    for (const auto& name : page::tonicNames()) out << text(name);
    return out;
}


QVariantList ChordsWrap::autoplayModes() const
{
    QVariantList out;
    for (const auto& e : page::autoplayEntries(m_s)) out.append(entryMap(e));
    return out;
}

QVariantList ChordsWrap::autoplayStyles() const
{
    QVariantList out;
    for (const auto& style : page::autoplayStyles(m_s)) {
        QVariantList variations;
        for (const auto& v : style.variations)
            variations.append(QVariantMap{{QStringLiteral("index"), v.index}, {QStringLiteral("name"), text(v.name)},
                                          {QStringLiteral("description"), text(v.description)}});
        out.append(QVariantMap{{QStringLiteral("mode"), style.mode}, {QStringLiteral("title"), text(style.title)},
                               {QStringLiteral("variations"), variations}});
    }
    return out;
}

QVariantList ChordsWrap::zoneRanges() const
{
    QVariantList out;
    for (const auto& zones : page::zoneLabels(m_s)) out.append(textList(zones));
    return out;
}

namespace {
QVariantList menuItems(const std::vector<page::ChordMenuItem>& items)
{
    QVariantList out;
    for (const auto& i : items)
        out.append(QVariantMap{{QStringLiteral("label"), text(i.label)}, {QStringLiteral("chord"), text(i.chord)},
                               {QStringLiteral("tooltip"), text(i.tooltip)}, {QStringLiteral("checked"), i.checked},
                               {QStringLiteral("enabled"), i.enabled}});
    return out;
}
} // namespace

QVariantMap ChordsWrap::chordMenu(int strip) const
{
    const auto menu = page::chordMenu(m_s, strip);
    QVariantList roots;
    for (const auto& r : menu.roots)
        roots.append(QVariantMap{{QStringLiteral("title"), text(r.title)}, {QStringLiteral("checked"), r.checked},
                                 {QStringLiteral("chords"), menuItems(r.chords)}});
    return {{QStringLiteral("keyTitle"), text(menu.keyTitle)}, {QStringLiteral("keyChords"), menuItems(menu.keyChords)},
            {QStringLiteral("sevenths"), menuItems(menu.sevenths)}, {QStringLiteral("roots"), roots},
            {QStringLiteral("basses"), menuItems(menu.basses)}, {QStringLiteral("canClear"), menu.canClear},
            {QStringLiteral("seventhsChecked"), menu.seventhsChecked}, {QStringLiteral("rootsChecked"), menu.rootsChecked}};
}

QVariantList ChordsWrap::zoneShapes() const
{
    QVariantList out;
    for (const auto& zones : page::zoneDiagrams(m_s, m_presses.activeStrip(), m_presses.activeBass(), m_presses.activeZone(),
                                                m_presses.activeShape())) {
        QVariantList row;
        for (const auto& d : zones) {
            QVariantList marks;
            for (int m : d.marks) marks.append(m);
            row.append(QVariantMap{{QStringLiteral("marks"), marks}, {QStringLiteral("rows"), page::DiagramRows},
                                   {QStringLiteral("nut"), d.nut}, {QStringLiteral("fretLabel"), text(d.fretLabel)},
                                   {QStringLiteral("barreRow"), d.barreRow}, {QStringLiteral("barreFrom"), d.barreFrom},
                                   {QStringLiteral("barreTo"), d.barreTo}, {QStringLiteral("tab"), text(d.tab)}});
        }
        out.append(QVariant(row));
    }
    return out;
}

QVariantList ChordsWrap::progressions() const
{
    QVariantList out;
    for (const auto& p : page::progressionList(m_s))
        out.append(QVariantMap{{QStringLiteral("index"), p.index}, {QStringLiteral("name"), text(p.name)},
                               {QStringLiteral("description"), text(p.description)}});
    return out;
}

int ChordsWrap::currentProgression() const
{
    return valid() ? page::currentProgression(m_s) : -1;
}

bool ChordsWrap::setChord(int strip, const QString& name)
{
    if (!valid()) return false;
    const auto edit = page::withChord(m_s, strip, name.toStdString());
    if (!edit.error.empty()) { fail(text(edit.error)); return false; }
    if (!edit.settings) return false;
    clearError();
    return commit(edit.settings);
}

void ChordsWrap::setKey(int tonic, bool minor) { commit(page::withKey(m_s, tonic, minor)); }
bool ChordsWrap::applyProgression(int index) { return commit(page::withProgression(m_s, index)); }

bool ChordsWrap::resetToDefaults()
{
    return valid() && commit(chords::Settings{});
}

int ChordsWrap::keyOf(int strip, bool bass) const { return page::keyOf(strip, bass); }

ChordPlayer::KeyMapping ChordsWrap::keyMapping() const
{
    return page::keyMapping(AppSettingsWrap::storedChordZoneMapping().toStdString());
}

void ChordsWrap::press(int strip, bool bass, int velocity, int zone)
{
    if (!m_engine || !valid()) return;
    const bool wasWhole = m_presses.whole() >= 0;
    send(m_presses.press(strip, bass, velocity, zone, keyMapping()));
    if (wasWhole != (m_presses.whole() >= 0)) emit activeChanged();
}

void ChordsWrap::release(int strip, bool bass) { send(m_presses.release(strip, bass)); }

void ChordsWrap::pressWhole(int strip, int velocity)
{
    if (!valid()) return;
    send(m_presses.pressWhole(strip, velocity, keyMapping()));
    emit activeChanged();
}

void ChordsWrap::releaseWhole(int strip) { release(strip, false); }

void ChordsWrap::pollActive()
{
    const auto instrument = m_engine && valid() ? m_engine->trackInstrument(m_trackId) : nullptr;
    if (m_presses.follow(instrument.get())) emit activeChanged();
}

int ChordsWrap::convertClipToPianoTrack(int clipId)
{
    const auto clip = page::pianoClip(m_trackModel ? &m_trackModel->domain() : nullptr, m_s, valid(), m_trackId, clipId);
    if (!clip.error.empty()) { fail(text(clip.error)); return -1; }
    const auto pianoSettings = *m_trackModel->piano(m_trackId);
    const int piano = m_trackModel->addInstrumentTrackOfType(QString::fromUtf8(page::PianoTrackType.data(), qsizetype(page::PianoTrackType.size())));
    if (piano < 0) { fail(QString::fromUtf8(page::NoPianoTrack.data(), qsizetype(page::NoPianoTrack.size()))); return -1; }
    m_trackModel->setPiano(piano, pianoSettings);
    if (m_trackModel->addPatternClipAtBeat(piano, clip.start, clip.length, clip.notes) < 0) {
        fail(QString::fromUtf8(page::NoPianoNotes.data(), qsizetype(page::NoPianoNotes.size())));
        return -1;
    }
    clearError();
    return piano;
}
