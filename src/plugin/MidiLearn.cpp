#include "plugin/MidiLearn.h"
#include "plugin/PluginProcessor.h"

namespace
{
    const char* const kTag = "MidiLearn";
}

MidiLearn::MidiLearn (ElixirProcessor& p) : processor (p)
{
    startTimerHz (100);
}

MidiLearn::~MidiLearn()
{
    stopTimer();
}

void MidiLearn::pushFromAudio (const juce::MidiMessage& m) noexcept
{
    if (! m.isController() || m.getControllerNumber() >= 120)   // 120-127 are channel mode messages
        return;
    const auto packed = (uint32_t) ((m.getChannel() << 16) | (m.getControllerNumber() << 8) | m.getControllerValue());
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)
        queue[(size_t) scope.startIndex1] = packed;
}

void MidiLearn::timerCallback()
{
    const int n = fifo.getNumReady();
    if (n == 0)
        return;
    const auto scope = fifo.read (n);
    auto run = [this] (int start, int size)
    {
        for (int i = 0; i < size; ++i)
        {
            const auto v = queue[(size_t) (start + i)];
            handle ((int) (v >> 16), (int) ((v >> 8) & 0x7f), (int) (v & 0x7f));
        }
    };
    run (scope.startIndex1, scope.blockSize1);
    run (scope.startIndex2, scope.blockSize2);
}

void MidiLearn::handle (int channel, int cc, int value)
{
    const int key = channel * 128 + cc;
    const auto last = lastValue.find (key);
    const int previous = last != lastValue.end() ? last->second : -1;
    lastValue[key] = value;

    if (armed.isNotEmpty())
    {
        {
            const juce::ScopedLock sl (lock);
            links.erase (std::remove_if (links.begin(), links.end(), [&] (const Link& l)
                                         { return (l.channel == channel && l.cc == cc) || l.target == armed; }),
                         links.end());
            links.push_back ({ channel, cc, armed });
        }
        armed.clear();
        changed();
        return;
    }

    std::vector<juce::String> targets;
    {
        const juce::ScopedLock sl (lock);
        for (const auto& l : links)
            if (l.channel == channel && l.cc == cc)
                targets.push_back (l.target);
    }

    auto& model = processor.panelModel();
    for (const auto& target : targets)
    {
        if (target.startsWith ("knob"))
        {
            // like the LXR's pots: move the shown parameter by how far the controller moved
            if (previous < 0)
                continue;
            const int knob = juce::jlimit (0, 3, target.getTrailingIntValue() - 1);
            const auto t = model.knobTarget (knob);
            int lo = 0, hi = 0;
            model.rangeOf (t, lo, hi);
            if (hi <= lo)
                continue;
            auto& rem = knobRemainder[target];
            rem += (float) (value - previous) * (float) (hi - lo) / 127.0f;
            const int steps = (int) rem;
            rem -= (float) steps;
            if (value == 0 || value == 127)
                rem = 0.0f;
            if (steps == 0)
                continue;
            model.beginGesture (t);
            if (value == 0 || value == 127)
                model.setValue (t, value == 0 ? lo : hi);   // controller at its end stop: so is the value
            else
                model.nudge (t, steps);
            model.endGesture (t);
        }
        else if (target.startsWith ("button:"))
        {
            // a press is the value going up past the middle (momentary buttons send 127, then 0)
            const auto id = target.fromFirstOccurrenceOf ("button:", false, false);
            if (value >= 64 && (previous < 64))
                pressButton (id);
            else if (value < 64 && previous >= 64 && id.startsWith ("step"))
                model.stepReleased (id.getTrailingIntValue());   // let go of a PERF roll
        }
        else if (target == "encoder")
        {
            int steps = 0;
            const bool relativeValue = value <= 7 || value >= 121;
            const bool relativeBefore = previous < 0 || previous <= 7 || previous >= 121;
            if (relativeValue && relativeBefore)
                steps = value < 64 ? value : value - 128;           // endless encoder: +n / -n ("two's complement")
            else if (previous >= 0)
                steps = juce::jlimit (-8, 8, value - previous);     // ordinary knob: how far it moved
            for (int i = 0; i < std::abs (steps); ++i)
                model.encoderTurn (steps > 0 ? 1 : -1);
        }
        else if (target.startsWith ("param:"))
        {
            if (auto* prm = processor.parameters.getParameter (target.fromFirstOccurrenceOf ("param:", false, false)))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost ((float) value / 127.0f);
                prm->endChangeGesture();
            }
        }
    }
}

void MidiLearn::pressButton (const juce::String& id)
{
    auto& model = processor.panelModel();
    const int n = id.getTrailingIntValue();
    if (id.startsWith ("select"))      model.selectPressed (juce::jlimit (0, 7, n));
    else if (id.startsWith ("mode"))   model.modePressed (juce::jlimit (0, 3, n));
    else if (id.startsWith ("voice"))  model.voicePressed (juce::jlimit (0, 6, n));
    else if (id.startsWith ("step"))   model.stepPressed (juce::jlimit (0, 15, n), false);
    else if (id.startsWith ("fn"))     model.shiftFunction (juce::jlimit (8, 16, n));
    else if (id.startsWith ("bar"))    model.barPressed (juce::jlimit (0, 3, n));
    else if (id == "shift")            model.shiftPressed();
    else if (id == "copy")             model.copyPressed();
    else if (id == "rec")              model.recPressed();
    else if (id == "play")             model.playPressed();
    else if (id == "encoderclick")     model.encoderClick();
}

void MidiLearn::setLearnMode (bool on)
{
    learnMode = on;
    if (! on)
        armed.clear();
}

void MidiLearn::clear (const juce::String& target)
{
    {
        const juce::ScopedLock sl (lock);
        links.erase (std::remove_if (links.begin(), links.end(), [&] (const Link& l) { return l.target == target; }),
                     links.end());
    }
    changed();
}

void MidiLearn::clearAll()
{
    {
        const juce::ScopedLock sl (lock);
        links.clear();
    }
    changed();
}

juce::String MidiLearn::tagFor (const juce::String& target) const
{
    const juce::ScopedLock sl (lock);
    for (const auto& l : links)
        if (l.target == target)
            return "CC" + juce::String (l.cc) + (l.channel != 1 ? "/" + juce::String (l.channel) : juce::String());
    return {};
}

juce::String MidiLearn::describe (const juce::String& target) const
{
    if (target.startsWith ("button:"))
    {
        const auto id = target.fromFirstOccurrenceOf ("button:", false, false);
        const int n = id.getTrailingIntValue();
        const char* pages[] = { "OSC", "AEG", "MOD", "FM", "CLICK", "FIL", "LFO", "MIX" };
        const char* modes[] = { "VOICE", "PERF", "LOAD", "SAVE" };
        const char* voices[] = { "D1", "D2", "D3", "SN", "CY", "CH", "OH" };
        if (id.startsWith ("select")) return juce::String ("SELECT ") + pages[juce::jlimit (0, 7, n)];
        if (id.startsWith ("mode"))   return juce::String ("MODE ") + modes[juce::jlimit (0, 3, n)];
        if (id.startsWith ("voice"))  return juce::String ("VOICE ") + voices[juce::jlimit (0, 6, n)];
        if (id.startsWith ("step"))   return "STEP " + juce::String (n + 1);
        if (id.startsWith ("bar"))    return "BAR " + juce::String (n + 1);
        if (id == "encoderclick")     return "ENCODER PRESS";
        if (id.startsWith ("fn"))
        {
            const char* fns[] = { "KIT", "MORPH", "SONG", "PROJECT", "CONFIG", "RELOAD", "LAST STEP", "FX", "PATTERN" };
            return fns[juce::jlimit (8, 16, n) - 8];
        }
        return id.toUpperCase();
    }
    if (target == "encoder")
        return "THE ENCODER (turn)";
    if (target.startsWith ("knob"))
        return "KNOB " + juce::String (target.getTrailingIntValue()) + " (follows the display)";
    if (auto* prm = processor.parameters.getParameter (target.fromFirstOccurrenceOf ("param:", false, false)))
        return prm->getName (40).toUpperCase();
    return target;
}

void MidiLearn::changed()
{
    ++changes;
    processor.markStateChanged();
}

juce::ValueTree MidiLearn::toState() const
{
    juce::ValueTree tree (kTag);
    const juce::ScopedLock sl (lock);
    for (const auto& l : links)
    {
        juce::ValueTree link ("Link");
        link.setProperty ("channel", l.channel, nullptr);
        link.setProperty ("cc", l.cc, nullptr);
        link.setProperty ("target", l.target, nullptr);
        tree.appendChild (link, nullptr);
    }
    return tree;
}

void MidiLearn::fromState (const juce::ValueTree& tree)
{
    if (! tree.hasType (kTag))
        return;
    std::vector<Link> loaded;
    for (const auto& link : tree)
    {
        Link l;
        l.channel = juce::jlimit (1, 16, (int) link.getProperty ("channel", 1));
        l.cc = juce::jlimit (0, 119, (int) link.getProperty ("cc", 0));
        l.target = link.getProperty ("target").toString();
        if (l.target.isNotEmpty())
            loaded.push_back (l);
    }
    {
        const juce::ScopedLock sl (lock);
        links = std::move (loaded);
    }
    ++changes;
}

juce::File MidiLearn::defaultFile()
{
    const auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
    const auto file = appData.getChildFile ("Dzira").getChildFile ("midi-learn-default.xml");
    const auto old = appData.getChildFile ("Elixir").getChildFile ("midi-learn-default.xml");   // before the rename
    if (! file.existsAsFile() && old.existsAsFile() && file.getParentDirectory().createDirectory())
        old.copyFileTo (file);
    return file;
}

bool MidiLearn::saveAsDefault() const
{
    auto xml = toState().createXml();
    const auto file = defaultFile();
    return xml != nullptr && file.getParentDirectory().createDirectory() && xml->writeTo (file);
}

bool MidiLearn::loadDefault()
{
    const auto file = defaultFile();
    if (! file.existsAsFile())
        return false;
    if (auto xml = juce::XmlDocument::parse (file))
    {
        fromState (juce::ValueTree::fromXml (*xml));
        return true;
    }
    return false;
}
