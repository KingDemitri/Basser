// Settings shared by every Basser instance: Documents/Basser/settings.xml
#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace bsr {

class GlobalSettings
{
public:
    static GlobalSettings& get() { static GlobalSettings s; return s; }

    double getDouble (const juce::String& key, double def) { const juce::ScopedLock sl (lock); return props->getDoubleValue (key, def); }
    bool getBool (const juce::String& key, bool def) { const juce::ScopedLock sl (lock); return props->getBoolValue (key, def); }
    void set (const juce::String& key, const juce::var& v) { const juce::ScopedLock sl (lock); props->setValue (key, v); props->saveIfNeeded(); }

    static juce::File folder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Basser"); }
    static juce::File presetFolder() { return folder().getChildFile ("Presets"); }

private:
    GlobalSettings()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Basser";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        o.millisecondsBeforeSaving = 0;
        auto f = folder().getChildFile ("settings.xml");
        f.getParentDirectory().createDirectory();
        props = std::make_unique<juce::PropertiesFile> (f, o);
    }
    juce::CriticalSection lock;
    std::unique_ptr<juce::PropertiesFile> props;
};

} // namespace bsr
