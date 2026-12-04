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
        .withNativeFunction ("uiReady", [this] (const juce::Array<juce::var>&,
                                                juce::WebBrowserComponent::NativeFunctionCompletion complete)
        {
            uiReady = true;
            complete (buildStatePayload());
        })
        .withNativeFunction ("scanPlugins", [this] (const juce::Array<juce::var>&,
                                                    juce::WebBrowserComponent::NativeFunctionCompletion complete)
        {
            audioProcessor.getSubHost().startBackgroundScan();
            complete (true);
        })
        .withNativeFunction ("loadPlugin", [this] (const juce::Array<juce::var>& args,
                                                   juce::WebBrowserComponent::NativeFunctionCompletion complete)
        {
            if (args.isEmpty())
            {
                complete ("Missing plugin identifier");
                return;
            }

            const juce::String identifier = args[0].toString();
            audioProcessor.getSubHost().loadPluginAsync (
                identifier,
                [complete = std::move (complete)] (bool ok, const juce::String& info) mutable
                {
                    auto* obj = new juce::DynamicObject();
                    obj->setProperty ("ok", ok);
                    obj->setProperty ("info", info);
                    complete (juce::var (obj));
                });
        })
        .withNativeFunction ("unloadPlugin", [this] (const juce::Array<juce::var>&,
                                                     juce::WebBrowserComponent::NativeFunctionCompletion complete)
        {
            audioProcessor.getSubHost().unloadPlugin();
            complete (true);
        })
        .withNativeFunction ("openPluginEditor", [this] (const juce::Array<juce::var>&,
                                                         juce::WebBrowserComponent::NativeFunctionCompletion complete)
        {
            audioProcessor.getSubHost().openHostedPluginEditor();
            complete (true);
        })
        .withNativeFunction ("setParam", [this] (const juce::Array<juce::var>& args,
                                                 juce::WebBrowserComponent::NativeFunctionCompletion complete)
        {
            if (args.size() >= 2)
                setParamFromUi (args[0].toString(), static_cast<float> (args[1]));
            complete (true);
        });

    webBrowser = std::make_unique<juce::WebBrowserComponent> (options);
    addAndMakeVisible (webBrowser.get());
    webBrowser->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());

    startTimerHz (60);
}

AuraFieldAudioProcessorEditor::~AuraFieldAudioProcessorEditor()
{
    stopTimer();
}

void AuraFieldAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xfff3f4f6));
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
    const auto& subHost = audioProcessor.getSubHost();
    const auto& apvts = audioProcessor.getApvts();

    auto* root = new juce::DynamicObject();
    root->setProperty ("rms", snapshot.rms);
    root->setProperty ("centroid", snapshot.spectralCentroidNorm);
    root->setProperty ("flux", snapshot.spectralFlux);
    root->setProperty ("stereoWidth", snapshot.stereoWidth);
    root->setProperty ("needsSustain", snapshot.needsSustain);

    juce::Array<juce::var> energyArr;
    juce::Array<juce::var> deficitArr;
    for (int i = 0; i < 4; ++i)
    {
        energyArr.add (snapshot.bandEnergy[static_cast<size_t> (i)]);
        deficitArr.add (snapshot.bandDeficit[static_cast<size_t> (i)]);
    }
    root->setProperty ("bandEnergy", energyArr);
    root->setProperty ("bandDeficit", deficitArr);

    auto makePocketVar = [] (const aurafield::PocketRecommendation& p, bool isPrimary) -> juce::var
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("zone", static_cast<int> (p.zone));
        obj->setProperty ("zoneName", p.zoneName);
        obj->setProperty ("freqRange", p.freqRangeLabel);
        obj->setProperty ("preferredTag", p.preferredTag);
        obj->setProperty ("deficit", p.deficit);
        obj->setProperty ("x", p.centerX);
        obj->setProperty ("y", p.centerY);
        obj->setProperty ("isPrimary", isPrimary);
        return juce::var (obj);
    };

    root->setProperty ("missingPocket", makePocketVar (snapshot.missingPocket, true));

    juce::Array<juce::var> pocketsArr;
    for (const auto& p : snapshot.activePockets)
        pocketsArr.add (makePocketVar (p, p.zone == snapshot.missingPocket.zone));
    root->setProperty ("missingPockets", pocketsArr);

    auto* chordObj = new juce::DynamicObject();
    chordObj->setProperty ("name", snapshot.chordName);
    chordObj->setProperty ("confidence", snapshot.chordConfidence);
    chordObj->setProperty ("midiSidechain", snapshot.usingMidiSidechain);
    root->setProperty ("chord", juce::var (chordObj));

    auto* paramsObj = new juce::DynamicObject();
    paramsObj->setProperty ("genre", static_cast<int> (*apvts.getRawParameterValue ("genre")));
    paramsObj->setProperty ("autoFill", *apvts.getRawParameterValue ("autoFill") >= 0.5f);
    paramsObj->setProperty ("mix", *apvts.getRawParameterValue ("mix"));
    paramsObj->setProperty ("ducking", *apvts.getRawParameterValue ("ducking"));
    paramsObj->setProperty ("sensitivity", *apvts.getRawParameterValue ("sensitivity"));
    paramsObj->setProperty ("targetZone", static_cast<int> (*apvts.getRawParameterValue ("targetZone")));
    root->setProperty ("params", juce::var (paramsObj));

    auto* hostObj = new juce::DynamicObject();
    hostObj->setProperty ("scanning", subHost.isScanning());
    hostObj->setProperty ("scanProgress", subHost.getScanProgress());
    hostObj->setProperty ("loaded", subHost.hasLoadedPlugin());
    hostObj->setProperty ("loadedName", subHost.getLoadedPluginName());

    // Include recommendations cleanly without scanning overhead on every tick
    juce::Array<juce::var> recArray;
    const auto recs = subHost.getRecommendations (snapshot.missingPocket, 6);
    for (const auto& r : recs)
    {
        auto* rObj = new juce::DynamicObject();
        rObj->setProperty ("id", r.identifier);
        rObj->setProperty ("name", r.name);
        rObj->setProperty ("manufacturer", r.manufacturer);
        rObj->setProperty ("format", r.formatName);
        rObj->setProperty ("score", r.matchScore);
        juce::Array<juce::var> tagsArr;
        for (const auto& t : r.tags)
            tagsArr.add (t);
        rObj->setProperty ("tags", tagsArr);
        recArray.add (juce::var (rObj));
    }
    hostObj->setProperty ("recommendations", recArray);
    root->setProperty ("host", juce::var (hostObj));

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

    if (cleanPath == "fluid.js")
    {
        return juce::WebBrowserComponent::Resource {
            toByteVector (BinaryData::fluid_js, BinaryData::fluid_jsSize),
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
