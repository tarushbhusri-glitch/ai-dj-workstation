#include "aidj/control/MidiMapping.h"

#include <algorithm>
#include <array>
#include <sstream>

namespace aidj::control
{

namespace
{
constexpr std::array<MidiActionInfo, static_cast<std::size_t> (MidiAction::count)> kInfo { {
    { "play_pause", "Play / pause", true, false },
    { "cue", "Cue", true, false },
    { "sync", "Sync", true, false },
    { "key_lock", "Key lock", true, false },
    { "hot_cue_1", "Hot cue 1", true, false },
    { "hot_cue_2", "Hot cue 2", true, false },
    { "hot_cue_3", "Hot cue 3", true, false },
    { "hot_cue_4", "Hot cue 4", true, false },
    { "auto_loop", "Loop 4 beats", true, false },
    { "loop_exit", "Exit loop", true, false },
    { "beat_jump_back", "Beat jump back", true, false },
    { "beat_jump_forward", "Beat jump forward", true, false },
    { "headphone_cue", "Headphone cue", true, false },
    { "volume", "Channel volume", true, true },
    { "tempo", "Tempo fader", true, true },
    { "eq_low", "EQ low", true, true },
    { "eq_mid", "EQ mid", true, true },
    { "eq_high", "EQ high", true, true },
    { "filter", "Filter", true, true },
    { "trim", "Trim / gain", true, true },
    { "jog", "Jog wheel (nudge)", true, true },
    { "crossfader", "Crossfader", false, true },
    { "master_gain", "Master volume", false, true },
    { "ai_mix_now", "AI: mix now", false, false },
    { "ai_skip", "AI: pick another track", false, false },
    { "ai_like", "AI: like this track", false, false },
    { "ai_dislike", "AI: dislike this track", false, false },
    { "emergency_stop", "Emergency stop", false, false },
} };

const char* kindName (MidiEvent::Kind k)
{
    switch (k)
    {
        case MidiEvent::Kind::noteOn:
        case MidiEvent::Kind::noteOff: return "note";
        case MidiEvent::Kind::controlChange: return "cc";
        case MidiEvent::Kind::pitchBend: return "pitchbend";
    }
    return "cc";
}

std::string noteName (int n)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return std::string (names[((n % 12) + 12) % 12]) + std::to_string (n / 12 - 2);   // 60 = C3 (common DJ convention)
}
} // namespace

const MidiActionInfo& info (MidiAction a) noexcept
{
    return kInfo[std::min (static_cast<std::size_t> (a), kInfo.size() - 1)];
}

std::optional<MidiAction> actionFromId (const std::string& id) noexcept
{
    for (std::size_t i = 0; i < kInfo.size(); ++i)
        if (id == kInfo[i].id)
            return static_cast<MidiAction> (i);
    return std::nullopt;
}

bool MidiBinding::matches (const MidiEvent& e) const noexcept
{
    if (e.channel != channel)
        return false;
    const auto k = e.kind == MidiEvent::Kind::noteOff ? MidiEvent::Kind::noteOn : e.kind;
    if (k != kind)
        return false;
    return kind == MidiEvent::Kind::pitchBend || e.number == number;
}

std::string MidiBinding::describe() const
{
    std::ostringstream s;
    if (kind == MidiEvent::Kind::noteOn || kind == MidiEvent::Kind::noteOff)
        s << "Note " << noteName (number);
    else if (kind == MidiEvent::Kind::pitchBend)
        s << "Pitch bend";
    else
        s << "CC " << number;
    s << " ch " << channel;
    if (relative)
        s << " (relative)";
    return s.str();
}

std::optional<MidiCommand> MidiMap::process (const MidiEvent& e) const
{
    for (const auto& b : bindings)
    {
        if (! b.matches (e))
            continue;
        MidiCommand c;
        c.action = b.action;
        c.deck = info (b.action).perDeck ? b.deck : 0;
        const auto& inf = info (b.action);
        if (inf.continuous)
        {
            if (e.kind == MidiEvent::Kind::pitchBend)
                c.value = e.value / 16383.0;
            else if (e.kind == MidiEvent::Kind::controlChange)
                c.value = b.relative ? std::clamp ((e.value >= 64 ? e.value - 128 : e.value) / 63.0, -1.0, 1.0)   // two's complement
                                     : e.value / 127.0;
            else
                c.value = e.kind == MidiEvent::Kind::noteOn && e.value > 0 ? 1.0 : 0.0;
            if (b.relative && e.kind == MidiEvent::Kind::controlChange && e.value == 0)
                c.value = 0.0;
            return c;
        }
        // Buttons act on press only. A note on with velocity 0 is a release.
        const bool pressed = (e.kind == MidiEvent::Kind::noteOn && e.value > 0) || (e.kind == MidiEvent::Kind::controlChange && e.value >= 64);
        if (! pressed)
            return std::nullopt;
        c.value = 1.0;
        c.press = true;
        return c;
    }
    return std::nullopt;
}

void MidiMap::beginLearn (MidiAction action, int deck) noexcept
{
    learning = std::make_pair (action, info (action).perDeck ? deck : 0);
}

bool MidiMap::learn (const MidiEvent& e)
{
    if (! learning)
        return false;
    if (e.kind == MidiEvent::Kind::noteOff || (e.kind == MidiEvent::Kind::noteOn && e.value == 0))
        return false;   // wait for a press / movement
    MidiBinding b;
    b.action = learning->first;
    b.deck = learning->second;
    b.kind = e.kind;
    b.channel = e.channel;
    b.number = e.kind == MidiEvent::Kind::pitchBend ? 0 : e.number;
    // Jog wheels and endless encoders send small steps around 0 / 127 (or 63 / 65).
    b.relative = b.action == MidiAction::jog && e.kind == MidiEvent::Kind::controlChange;
    // One control, one action: remove other bindings of the same control.
    bindings.erase (std::remove_if (bindings.begin(), bindings.end(),
                                    [&] (const MidiBinding& o) {
                                        return o.channel == b.channel && o.kind == b.kind && o.number == b.number;
                                    }),
                    bindings.end());
    set (b);
    learning.reset();
    return true;
}

void MidiMap::set (MidiBinding b)
{
    if (! info (b.action).perDeck)
        b.deck = 0;
    clear (b.action, b.deck);
    bindings.push_back (b);
}

void MidiMap::clear (MidiAction action, int deck)
{
    const auto d = info (action).perDeck ? deck : 0;
    bindings.erase (std::remove_if (bindings.begin(), bindings.end(), [&] (const MidiBinding& o) { return o.action == action && o.deck == d; }),
                    bindings.end());
}

const MidiBinding* MidiMap::find (MidiAction action, int deck) const noexcept
{
    const auto d = info (action).perDeck ? deck : 0;
    for (const auto& b : bindings)
        if (b.action == action && b.deck == d)
            return &b;
    return nullptr;
}

std::string MidiMap::save() const
{
    std::ostringstream s;
    for (const auto& b : bindings)
        s << info (b.action).id << " " << b.deck << " " << kindName (b.kind) << " " << b.channel << " " << b.number << " "
          << (b.relative ? 1 : 0) << "\n";
    return s.str();
}

int MidiMap::load (const std::string& text)
{
    bindings.clear();
    int bad = 0;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream l (line);
        std::string id, kind;
        MidiBinding b;
        int rel = 0;
        if (! (l >> id >> b.deck >> kind >> b.channel >> b.number >> rel))
        {
            ++bad;
            continue;
        }
        const auto a = actionFromId (id);
        if (! a || b.channel < 1 || b.channel > 16 || b.number < 0 || b.number > 127 || b.deck < 0 || b.deck > 1)
        {
            ++bad;
            continue;
        }
        b.action = *a;
        b.kind = kind == "note" ? MidiEvent::Kind::noteOn : kind == "pitchbend" ? MidiEvent::Kind::pitchBend : MidiEvent::Kind::controlChange;
        b.relative = rel != 0;
        set (b);
    }
    return bad;
}

} // namespace aidj::control
