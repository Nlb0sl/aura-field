#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
juce::String getMimeTypeForPath (const juce::String& path)
{
    if (path.endsWithIgnoreCase (".html")) return "text/html";
    if (path.endsWithIgnoreCase (".css"))  return "text/css";
    if (path.endsWithIgnoreCase (".js"))   return "application/javascript";
    if (path.endsWithIgnoreCase (".json")) return "application/json";
    if (path.endsWithIgnoreCase (".svg"))  return "image/svg+xml";
    return "application/octet-stream";
}

std::vector<std::byte> toByteVector (const char* data, int size)
{
    std::vector<std::byte> vec (static_cast<size_t> (size));
    std::memcpy (vec.data(), data, static_cast<size_t> (size));
    return vec;
}

const char* overlapStatus (aurafield::OverlapResult::Status status)
{
    using Status = aurafield::OverlapResult::Status;
    switch (status)
    {
        case Status::noSenders: return "noSenders";
        case Status::stopped:   return "stopped";
        case Status::noClock:   return "noClock";
        case Status::waiting:   return "waiting";
        case Status::quiet:     return "quiet";
        case Status::separate:  return "separate";
        case Status::single:    return "single";
        case Status::overlap:   return "overlap";
    }
    return "waiting";
}
} // namespace

AuraFieldAudioProcessorEditor::AuraFieldAudioProcessorEditor (AuraFieldAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setSize (1040, 680);
    setResizable (true, true);
    setResizeLimits (860, 560, 1920, 1200);

    auto options = juce::WebBrowserComponent::Options{}
        .withNativeIntegrationEnabled()
        .withResourceProvider ([this] (const juce::String& url) { return provideResource (url); })
        .withEventListener ("auraUiReady", [this] (juce::var)
        {
            uiReady = true;
            timerCallback();
        })
        .withEventListener ("auraSetParameter", [this] (juce::var payload)
        {
            const auto id = payload.getProperty ("id", {}).toString();
            if (id == "genre" || id == "sensitivity" || id == "linkGroup")
                setParamFromUi (id, static_cast<float> (payload.getProperty ("value", 0.0)));
        })
        .withEventListener ("auraOverlapRegion", [this] (juce::var payload)
        {
            const auto band = static_cast<int> (payload.getProperty ("band", -1));
            const auto first = static_cast<int> (payload.getProperty ("firstLane", -1));
            const auto last = static_cast<int> (payload.getProperty ("lastLane", -1));
            if (band < 0 || first < 0 || last < first || band >= static_cast<int> (aurafield::AnalysisSnapshot::frequencyBands)
                || last >= static_cast<int> (aurafield::AnalysisSnapshot::stereoLanes))
            {
                overlapRegion.reset();
                return;
            }
            overlapRegion = aurafield::OverlapRegion { static_cast<size_t> (band), static_cast<size_t> (first),
                                                       static_cast<size_t> (last) };
        });

    webBrowser = std::make_unique<juce::WebBrowserComponent> (options);
    addAndMakeVisible (webBrowser.get());
    webBrowser->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());

    startTimerHz (30);
}

AuraFieldAudioProcessorEditor::~AuraFieldAudioProcessorEditor()
{
    stopTimer();
}

void AuraFieldAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff101918));
}

void AuraFieldAudioProcessorEditor::resized()
{
    if (webBrowser != nullptr)
        webBrowser->setBounds (getLocalBounds());
}

void AuraFieldAudioProcessorEditor::timerCallback()
{
    if (! uiReady || webBrowser == nullptr)
        return;

    webBrowser->emitEventIfBrowserIsVisible ("auraFrame", buildStatePayload());
}

void AuraFieldAudioProcessorEditor::setParamFromUi (const juce::String& paramId, float value)
{
    if (auto* param = audioProcessor.getApvts().getParameter (paramId))
    {
        const float normalized = param->convertTo0to1 (value);
        param->beginChangeGesture();
        param->setValueNotifyingHost (normalized);
        param->endChangeGesture();
    }
}

juce::var AuraFieldAudioProcessorEditor::buildStatePayload() const
{
    const auto snapshot = audioProcessor.getLatestSnapshot();
    const auto& apvts = audioProcessor.getApvts();

    auto* root = new juce::DynamicObject();
    root->setProperty ("rms", snapshot.rms);
    root->setProperty ("centroid", snapshot.spectralCentroidNorm);
    root->setProperty ("flux", snapshot.spectralFlux);
    root->setProperty ("stereoWidth", snapshot.stereoWidth);
    root->setProperty ("needsSustain", snapshot.needsSustain);

    juce::Array<juce::var> referenceArr;
    juce::Array<juce::var> spatialArr;
    for (int i = 0; i < 4; ++i)
    {
        const auto index = static_cast<size_t> (i);
        referenceArr.add (snapshot.bandReference[index]);
        juce::Array<juce::var> row;
        for (const auto energy : snapshot.spatialEnergy[index])
            row.add (energy);
        spatialArr.add (juce::var (row));
    }
    root->setProperty ("bandReference", referenceArr);
    root->setProperty ("spatialEnergy", spatialArr);

    auto* chordObj = new juce::DynamicObject();
    chordObj->setProperty ("name", snapshot.chordName);
    chordObj->setProperty ("confidence", snapshot.chordConfidence);
    chordObj->setProperty ("midiSidechain", snapshot.usingMidiSidechain);
    root->setProperty ("chord", juce::var (chordObj));

    auto* paramsObj = new juce::DynamicObject();
    paramsObj->setProperty ("genre", static_cast<int> (*apvts.getRawParameterValue ("genre")));
    paramsObj->setProperty ("sensitivity", apvts.getRawParameterValue ("sensitivity")->load());
    const auto group = static_cast<int> (apvts.getRawParameterValue ("linkGroup")->load());
    paramsObj->setProperty ("linkGroup", group);
    root->setProperty ("params", juce::var (paramsObj));
    if (overlapRegion)
    {
        const auto region = *overlapRegion;
        const auto result = audioProcessor.getOverlap (region);
        auto* overlap = new juce::DynamicObject();
        overlap->setProperty ("key", juce::String (static_cast<int> (region.band)) + ":" + juce::String (static_cast<int> (region.firstLane))
                                      + ":" + juce::String (static_cast<int> (region.lastLane)));
        overlap->setProperty ("status", overlapStatus (result.status));
        overlap->setProperty ("group", group);
        overlap->setProperty ("connected", result.connected);
        overlap->setProperty ("synced", result.synced);
        juce::Array<juce::var> items;
        for (const auto& track : result.tracks)
        {
            auto* item = new juce::DynamicObject();
            item->setProperty ("id", track.id);
            item->setProperty ("name", track.name);
            const auto colour = track.colour.isTransparent() ? juce::String()
                : "#" + juce::String::toHexString (static_cast<int> (track.colour.getARGB() & 0xffffffu)).paddedLeft ('0', 6);
            item->setProperty ("colour", colour);
            item->setProperty ("share", track.share);
            items.add (juce::var (item));
        }
        overlap->setProperty ("tracks", items);
        root->setProperty ("overlap", juce::var (overlap));
    }

    return juce::var (root);
}

std::optional<juce::WebBrowserComponent::Resource> AuraFieldAudioProcessorEditor::provideResource (const juce::String& url)
{
    auto cleanPath = url;
    if (cleanPath.startsWith ("/"))
        cleanPath = cleanPath.substring (1);

    if (cleanPath.isEmpty() || cleanPath == "index.html")
    {
        return juce::WebBrowserComponent::Resource {
            toByteVector (BinaryData::index_html, BinaryData::index_htmlSize),
            getMimeTypeForPath (".html")
        };
    }

    if (cleanPath == "style.css")
    {
        return juce::WebBrowserComponent::Resource {
            toByteVector (BinaryData::style_css, BinaryData::style_cssSize),
            getMimeTypeForPath (".css")
        };
    }

    if (cleanPath == "field.js")
    {
        return juce::WebBrowserComponent::Resource {
            toByteVector (BinaryData::field_js, BinaryData::field_jsSize),
            getMimeTypeForPath (".js")
        };
    }

    if (cleanPath == "app.js")
    {
        return juce::WebBrowserComponent::Resource {
            toByteVector (BinaryData::app_js, BinaryData::app_jsSize),
            getMimeTypeForPath (".js")
        };
    }

    return std::nullopt;
}
