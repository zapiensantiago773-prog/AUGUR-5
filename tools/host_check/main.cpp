// augur_host_check: loads the built AUGUR-5.vst3 the way a DAW does (JUCE's VST3 hosting) and checks that a saved
// session or rack preset comes back exactly as it was saved: every parameter, the preset's name, the rack order of the
// effects, the AUGURY scene and the sound. Three ways a host restores a plugin (D-071):
//   1. the session as saved, read back from the running instance;
//   2. the DAW closes and reopens: a new instance gets the state before prepareToPlay (Live, Reaper, Cubase), as
//      when an Instrument Rack preset is dropped on a track;
//   3. the state restored into an instance that is already prepared and was playing another sound.
//
//   augur_host_check <AUGUR-5.vst3> [processor-state.bin]
//
// processor-state.bin: a raw VST3 component state, e.g. the <ProcessorState> Ableton Live keeps (in hexadecimal) in
// the PluginDevice of an .als or .adg (both gzip).

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <cmath>
#include <iostream>
#include <map>

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

// JUCE's VST3 hosting stores {IComponent, IEditController} as base64 children of a "VST3PluginState" element.
juce::MemoryBlock wrapComponentState (const juce::MemoryBlock& raw)
{
    juce::XmlElement state ("VST3PluginState");
    state.createNewChildElement ("IComponent")->addTextElement (raw.toBase64Encoding());
    juce::MemoryBlock out;
    juce::AudioProcessor::copyXmlToBinary (state, out);
    return out;
}

std::unique_ptr<juce::XmlElement> pluginXml (const juce::MemoryBlock& hostState)
{
    auto outer = juce::AudioProcessor::getXmlFromBinary (hostState.getData(), static_cast<int> (hostState.getSize()));
    if (outer == nullptr)
        return {};
    auto* comp = outer->getChildByName ("IComponent");
    if (comp == nullptr)
        return {};
    juce::MemoryBlock raw;
    raw.fromBase64Encoding (comp->getAllSubText());
    return juce::AudioProcessor::getXmlFromBinary (raw.getData(), static_cast<int> (raw.getSize()));
}

std::map<juce::String, double> paramValues (const juce::XmlElement& xml)
{
    std::map<juce::String, double> m;
    for (auto* e : xml.getChildWithTagNameIterator ("PARAM"))
        m[e->getStringAttribute ("id")] = e->getDoubleAttribute ("value");
    return m;
}

struct Render
{
    std::vector<float> left;
    double rms = 0.0;
};

Render play (juce::AudioPluginInstance& p, const std::vector<int>& notes, int blocks)
{
    Render r;
    juce::AudioBuffer<float> buf (2, blockSize);
    double sum = 0.0;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            for (int n : notes)
                midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        if (b == blocks - 1)
            for (int n : notes)
                midi.addEvent (juce::MidiMessage::noteOff (1, n), blockSize - 1);
        buf.clear();
        p.processBlock (buf, midi);
        // Both channels: with SPREAD BY VOICE each voice sits at its own place, and an instance that played before
        // plays the next chord on other voices (rotation): one channel alone would differ by their places.
        for (int i = 0; i < blockSize; ++i)
        {
            const float l = buf.getSample (0, i), rr = buf.getSample (1, i);
            r.left.push_back (l);
            sum += 0.5 * (static_cast<double> (l) * l + static_cast<double> (rr) * rr);
        }
    }
    r.rms = std::sqrt (sum / static_cast<double> (r.left.size()));
    return r;
}

// Every parameter, the preset's name, the rack order and the AUGURY scene.
int compareStates (const juce::XmlElement& a, const juce::XmlElement& b, const char* what)
{
    int failures = 0;
    const auto pa = paramValues (a), pb = paramValues (b);
    for (const auto& [id, v] : pa)
    {
        const auto it = pb.find (id);
        if (it == pb.end())
        {
            std::cout << "  " << what << ": " << id << " missing\n";
            ++failures;
        }
        else if (std::abs (it->second - v) > 1e-4 * std::max (1.0, std::abs (v)))
        {
            std::cout << "  " << what << ": " << id << " " << v << " -> " << it->second << "\n";
            ++failures;
        }
    }
    for (const char* attribute : { "presetName", "fxOrder" })
        if (a.getStringAttribute (attribute) != b.getStringAttribute (attribute))
        {
            std::cout << "  " << what << ": " << attribute << " '" << a.getStringAttribute (attribute) << "' -> '" << b.getStringAttribute (attribute)
                      << "'\n";
            ++failures;
        }
    const auto* sa = a.getChildByName ("AUGURY");
    const auto* sb = b.getChildByName ("AUGURY");
    const auto sceneText = [] (const juce::XmlElement* e) { return e != nullptr ? e->toString (juce::XmlElement::TextFormat().singleLine()) : juce::String(); };
    if (sceneText (sa) != sceneText (sb))
    {
        std::cout << "  " << what << ": the AUGURY scene differs\n";
        ++failures;
    }
    return failures;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc < 2)
    {
        std::cout << "usage: augur_host_check <AUGUR-5.vst3> [processor-state.bin]\n";
        return 2;
    }
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, juce::String (argv[1]));
    if (types.isEmpty())
    {
        std::cout << "no plug-in found in " << argv[1] << "\n";
        return 2;
    }
    std::cout << "plug-in: " << types[0]->name << " " << types[0]->version << " (" << types[0]->manufacturerName << ")\n";
    const auto create = [&] {
        juce::String error;
        auto p = format.createInstanceFromDescription (*types[0], sampleRate, blockSize, error);
        if (p == nullptr)
            std::cout << "could not create the plug-in: " << error << "\n";
        return p;
    };
    const std::vector<int> chord { 48, 55, 64 };
    int failures = 0;

    // 1. A session: a saved Live project's or rack's state, or a sound made in the plug-in (its parameters moved by the
    //    host, a preset name, the effects reordered, as after picking a preset and dragging a unit).
    auto a = create();
    if (a == nullptr)
        return 2;
    a->setPlayConfigDetails (0, 2, sampleRate, blockSize);
    a->prepareToPlay (sampleRate, blockSize);
    pump (50);
    play (*a, chord, 20);
    juce::MemoryBlock original;
    if (argc > 2)
    {
        juce::File (juce::String (argv[2])).loadFileAsData (original);
        const auto wrapped = wrapComponentState (original);
        a->setStateInformation (wrapped.getData(), static_cast<int> (wrapped.getSize())); // opened while it plays
    }
    else
    {
        juce::Random rnd (37);
        for (auto* p : a->getParameters())
        {
            const auto name = p->getName (64);
            // The host moves what a player would; MORPH X / Y would fly the bird (no corners: nothing happens).
            if (p->isAutomatable() && ! name.containsIgnoreCase ("bypass") && ! name.startsWithIgnoreCase ("MIDI CC") && ! name.startsWith ("Morph"))
                p->setValueNotifyingHost (0.25f + 0.5f * rnd.nextFloat());
        }
        pump (100);
        juce::MemoryBlock st;
        a->getStateInformation (st);
        auto xml = pluginXml (st);
        xml->setAttribute ("presetName", "Rack Test Sound");
        xml->setAttribute ("fxOrder", "3 1 0 2 7 5 6 4"); // its own format: the unit at each place, spaced
        juce::MemoryBlock raw;
        juce::AudioProcessor::copyXmlToBinary (*xml, raw);
        original = raw;
        const auto wrapped = wrapComponentState (raw);
        a->setStateInformation (wrapped.getData(), static_cast<int> (wrapped.getSize()));
    }
    pump (100);
    play (*a, chord, 20); // the same history as the reopened instance below: one chord first
    const auto renderA = play (*a, chord, 40);
    pump (50);
    juce::MemoryBlock saved;
    a->getStateInformation (saved);
    auto xmlA = pluginXml (saved);
    if (xmlA == nullptr)
    {
        std::cout << "FAIL: unreadable state\n";
        return 1;
    }
    std::cout << "saved: preset '" << xmlA->getStringAttribute ("presetName") << "', rack order " << xmlA->getStringAttribute ("fxOrder") << ", "
              << paramValues (*xmlA).size() << " parameters, AUGURY scene " << (xmlA->getChildByName ("AUGURY") != nullptr ? "yes" : "no")
              << ", rms " << renderA.rms << "\n";
    if (auto first = juce::AudioProcessor::getXmlFromBinary (original.getData(), static_cast<int> (original.getSize())))
    {
        // An older session gains the settings added since (with the values that keep its sound): compare what it has.
        juce::XmlElement trimmed (*xmlA);
        const auto had = paramValues (*first);
        for (auto* e = trimmed.getFirstChildElement(); e != nullptr;)
        {
            auto* next = e->getNextElement();
            if (e->hasTagName ("PARAM") && had.count (e->getStringAttribute ("id")) == 0)
                trimmed.removeChildElement (e, true);
            e = next;
        }
        failures += compareStates (*first, trimmed, "session -> running instance");
    }
    a->releaseResources();
    a.reset(); // the DAW closes

    // 2. Reopened: a new instance gets the state before it is prepared (a set reopened, a rack dropped on a track).
    auto b = create();
    b->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    pump (100);
    b->setPlayConfigDetails (0, 2, sampleRate, blockSize);
    b->prepareToPlay (sampleRate, blockSize);
    pump (100);
    play (*b, chord, 20);
    const auto renderB = play (*b, chord, 40);
    pump (50);
    juce::MemoryBlock reopened;
    b->getStateInformation (reopened);
    auto xmlB = pluginXml (reopened);
    failures += compareStates (*xmlA, *xmlB, "save -> reopen");
    std::cout << "reopened: preset '" << xmlB->getStringAttribute ("presetName") << "', rack order " << xmlB->getStringAttribute ("fxOrder") << ", rms "
              << renderB.rms << "\n";
    const double rmsDb = 20.0 * std::log10 ((renderB.rms + 1e-12) / (renderA.rms + 1e-12));
    std::cout << "sound: level change " << rmsDb << " dB\n";
    // Only a real session has a sound to compare: random values include noise, random modulation and envelopes of
    // seconds, so the first instance may still sound from before the change (MANTIS-37's host check does the same).
    if (argc > 2 && std::abs (rmsDb) > 0.5)
    {
        std::cout << "  the reopened sound is different\n";
        ++failures;
    }

    // 3. Restored into an instance that is prepared and was playing another sound.
    auto c = create();
    c->setPlayConfigDetails (0, 2, sampleRate, blockSize);
    c->prepareToPlay (sampleRate, blockSize);
    play (*c, { 60 }, 20);
    c->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    pump (100);
    play (*c, chord, 10);
    juce::MemoryBlock third;
    c->getStateInformation (third);
    failures += compareStates (*xmlA, *pluginXml (third), "restore into a running instance");

    std::cout << (failures == 0 ? "PASS\n" : "FAIL\n");
    return failures == 0 ? 0 : 1;
}
