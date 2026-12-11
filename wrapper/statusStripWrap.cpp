#include "statusStripWrap.h"

#include "common/engine/enginestatus.h"
#include "statusstrip.h"
#include "wrapper/common/engine/engineController.h"

#include <algorithm>
#include <limits>

StatusStripWrap::StatusStripWrap(QObject* parent) : QObject(parent)
{
    if (auto* engine = EngineController::instance()) {
        m_line.status(engine->status().toStdString());
        m_line.notice(engine->transportMessage().toStdString());
        connect(engine, &EngineController::audioInfoChanged, this, &StatusStripWrap::changed);
        connect(engine, &EngineController::transportMessageChanged, this, [this, engine] {
            m_line.notice(engine->transportMessage().toStdString());
            emit changed();
        });
        connect(engine, &EngineController::statusChanged, this, [this, engine] {
            m_line.status(engine->status().toStdString());
            emit changed();
        });
    }
}

QString StatusStripWrap::message() const
{
    return QString::fromStdString(m_line.text());
}

QString StatusStripWrap::sampleRateText() const
{
    const auto* e = EngineController::instance();
    return e ? QString::fromStdString(enginestatus::sampleRate(e->audioRate())) : QString();
}

QString StatusStripWrap::bufferText() const
{
    const auto* e = EngineController::instance();
    return e ? QString::fromStdString(statusstrip::buffer(e->bufferFrames(), e->audioRate())) : QString();
}

QString StatusStripWrap::bufferTooltip() const
{
    const auto* e = EngineController::instance();
    return e ? QString::fromStdString(statusstrip::bufferTooltip(e->bufferFrames(), e->requestedBufferFrames(), e->audioRate()))
             : QString();
}

int StatusStripWrap::xrunCount() const
{
    const auto* e = EngineController::instance();
    return e ? static_cast<int>(std::min<std::uint64_t>(e->xruns(), std::numeric_limits<int>::max())) : 0;
}

QString StatusStripWrap::xrunText() const
{
    const auto* e = EngineController::instance();
    return e ? QString::fromStdString(statusstrip::xruns(e->xruns())) : QString();
}

QString StatusStripWrap::xrunTooltip() const
{
    const auto* e = EngineController::instance();
    return e ? QString::fromStdString(statusstrip::xrunTooltip(e->xruns())) : QString();
}

void StatusStripWrap::resetXruns()
{
    if (auto* e = EngineController::instance()) e->resetXruns();
}
