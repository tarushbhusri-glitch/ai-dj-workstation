#include "MidiController.h"

#include "AppServices.h"

namespace aidj::app
{

using control::MidiAction;
using core::CommandType;

MidiController::MidiController (AppServices& s) : services (s)
{
    mapping.load (services.db().setting ("midi.mapping", ""));
    const auto enabled = juce::StringArray::fromLines (juce::String::fromUTF8 (services.db().setting ("midi.inputs", "").c_str()));
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (enabled.contains (d.identifier))
            services.devices().setMidiInputDeviceEnabled (d.identifier, true);
    services.devices().addMidiInputDeviceCallback ({}, this);
}

MidiController::~MidiController()
{
    services.devices().removeMidiInputDeviceCallback ({}, this);
}

std::vector<MidiController::Input> MidiController::inputs() const
{
    std::vector<Input> out;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        out.push_back ({ d.name, d.identifier, services.devices().isMidiInputDeviceEnabled (d.identifier) });
    return out;
}

void MidiController::setInputEnabled (const juce::String& identifier, bool enabled)
{
    services.devices().setMidiInputDeviceEnabled (identifier, enabled);
    juce::StringArray ids;
    for (const auto& i : inputs())
        if (i.enabled)
            ids.add (i.identifier);
    services.db().setSetting ("midi.inputs", ids.joinIntoString ("\n").toStdString());
}

void MidiController::beginLearn (MidiAction action, int deck)
{
    mapping.beginLearn (action, deck);
    if (onMappingChanged)
        onMappingChanged();
}

void MidiController::cancelLearn()
{
    mapping.cancelLearn();
    if (onMappingChanged)
        onMappingChanged();
}

void MidiController::clear (MidiAction action, int deck)
{
    mapping.clear (action, deck);
    save();
}

void MidiController::clearAll()
{
    mapping.clearAll();
    save();
}

void MidiController::save()
{
    services.db().setSetting ("midi.mapping", mapping.save());
    if (onMappingChanged)
        onMappingChanged();
}

void MidiController::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    control::MidiEvent e;
    e.channel = m.getChannel();
    if (m.isNoteOn())
    {
        e.kind = control::MidiEvent::Kind::noteOn;
        e.number = m.getNoteNumber();
        e.value = m.getVelocity();
    }
    else if (m.isNoteOff())
    {
        e.kind = control::MidiEvent::Kind::noteOff;
        e.number = m.getNoteNumber();
    }
    else if (m.isController())
    {
        e.kind = control::MidiEvent::Kind::controlChange;
        e.number = m.getControllerNumber();
        e.value = m.getControllerValue();
    }
    else if (m.isPitchWheel())
    {
        e.kind = control::MidiEvent::Kind::pitchBend;
        e.value = m.getPitchWheelValue();
    }
    else
    {
        return;   // clock, sysex, aftertouch: not used
    }
    // MIDI arrives on a device thread: act on the message thread.
    juce::MessageManager::callAsync ([this, e, weak = std::weak_ptr<bool> (alive)] {
        if (! weak.expired())
            handle (e);
    });
}

void MidiController::handle (const control::MidiEvent& e)
{
    if (mapping.isLearning())
    {
        const auto target = mapping.learningTarget();
        if (mapping.learn (e))
        {
            save();
            if (onActivity && target)
                onActivity ("Learned " + juce::String (control::info (target->first).label)
                            + (control::info (target->first).perDeck ? (target->second == 0 ? " (deck A)" : " (deck B)") : "")
                            + ": " + juce::String (mapping.find (target->first, target->second)->describe()));
        }
        return;
    }
    if (const auto c = mapping.process (e))
        perform (*c);
}

void MidiController::perform (const control::MidiCommand& c)
{
    auto& deck = services.deck (c.deck);
    auto& engine = services.engine();
    const auto snap = engine.snapshot (c.deck);
    const auto v = c.value;
    switch (c.action)
    {
        case MidiAction::playPause: deck.playPause(); break;
        case MidiAction::cue: deck.cue(); break;
        case MidiAction::sync: deck.sync (1 - c.deck); break;
        case MidiAction::keyLock: deck.setKeyLock (! snap.keyLock); break;
        case MidiAction::hotCue1: deck.triggerHotCue (0); break;
        case MidiAction::hotCue2: deck.triggerHotCue (1); break;
        case MidiAction::hotCue3: deck.triggerHotCue (2); break;
        case MidiAction::hotCue4: deck.triggerHotCue (3); break;
        case MidiAction::autoLoop: deck.beatLoop (4.0); break;
        case MidiAction::loopExit: deck.exitLoop(); break;
        case MidiAction::beatJumpBack: deck.beatJump (-4.0); break;
        case MidiAction::beatJumpForward: deck.beatJump (4.0); break;
        case MidiAction::headphoneCue: deck.setCue (! snap.cue); break;
        case MidiAction::volume: deck.setVolume (v); break;
        case MidiAction::tempo: deck.setTempoPercent ((v * 2.0 - 1.0) * deck.tempoRange()); break;
        case MidiAction::eqLow:
        case MidiAction::eqMid:
        case MidiAction::eqHigh:
        {
            const int band = c.action == MidiAction::eqLow ? 0 : c.action == MidiAction::eqMid ? 1 : 2;
            const auto gain = v < 0.5 ? v * 2.0 : 1.0 + (v - 0.5) * 2.0 * (core::EngineLimits::kMaxEqGain - 1.0);
            deck.setEq (band, v < 0.02 ? 0.0 : gain);
            break;
        }
        case MidiAction::filter: deck.setFilter (std::abs (v - 0.5) < 0.02 ? 0.0 : v * 2.0 - 1.0); break;
        case MidiAction::trim: deck.setTrim (v * core::EngineLimits::kMaxDeckGain); break;
        case MidiAction::jog:
        {
            if (v == 0.0)
                break;
            deck.post (CommandType::nudge, juce::jlimit (-core::EngineLimits::kMaxNudge, core::EngineLimits::kMaxNudge, v * 0.3));
            juce::Timer::callAfterDelay (90, [this, d = c.deck, weak = std::weak_ptr<bool> (alive)] {
                if (! weak.expired())
                    services.deck (d).post (CommandType::nudge, 0.0);
            });
            break;
        }
        case MidiAction::crossfader: engine.post ({ CommandType::setCrossfader, 0, v * 2.0 - 1.0, 0.0 }); break;
        case MidiAction::masterGain: engine.post ({ CommandType::setMasterGain, 0, v * core::EngineLimits::kMaxMasterGain, 0.0 }); break;
        case MidiAction::aiMixNow: services.autoDj().mixNow(); break;
        case MidiAction::aiSkip: services.autoDj().skipNext(); break;
        case MidiAction::aiLike: services.autoDj().rateCurrent (true); break;
        case MidiAction::aiDislike: services.autoDj().rateCurrent (false); break;
        case MidiAction::emergencyStop: services.autoDj().emergencyStop(); break;
        case MidiAction::count: break;
    }
    if (onActivity && ! control::info (c.action).continuous)
        onActivity (juce::String ("MIDI: ") + control::info (c.action).label
                    + (control::info (c.action).perDeck ? (c.deck == 0 ? " (deck A)" : " (deck B)") : ""));
}

} // namespace aidj::app
