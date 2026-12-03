#include "CrossPlatformPluginHost.h"

#include <algorithm>
#include <limits>

namespace daw::native {
namespace {

juce::String normalized(juce::String text) {
  return text.trim().toLowerCase().replaceCharacter('&', ' ');
}

bool sameIdentity(const juce::PluginDescription& candidate, const PortablePluginId& id) {
  return id.name.isNotEmpty() &&
         id.manufacturer.isNotEmpty() &&
         candidate.isInstrument == id.instrument &&
         normalized(candidate.name) == normalized(id.name) &&
         normalized(candidate.manufacturerName) == normalized(id.manufacturer);
}

bool isVst3(const juce::PluginDescription& description) {
  return description.pluginFormatName.containsIgnoreCase("vst3");
}

} // namespace

CrossPlatformPluginHost::CrossPlatformPluginHost() {
  formats_.addDefaultFormats();
}

juce::StringArray CrossPlatformPluginHost::supportedFormats() {
  juce::StringArray result;
#if JUCE_PLUGINHOST_VST3
  result.add("VST3");
#endif
#if JUCE_PLUGINHOST_VST
  result.add("VST2");
#endif
#if JUCE_MAC && JUCE_PLUGINHOST_AU
  result.add("AU");
#endif
  return result;
}

juce::FileSearchPath CrossPlatformPluginHost::defaultSearchPaths() {
  juce::FileSearchPath paths;
  const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
  const auto add = [&paths](const juce::String& path) {
    const juce::File directory(path);
    paths.addIfNotAlreadyThere(directory);
  };

#if JUCE_WINDOWS
  add("C:/Program Files/Common Files/VST3");
  add("C:/Program Files/VSTPlugins");
  add("C:/Program Files/Native Instruments/VSTPlugins 64 bit");
  add("C:/Program Files/Steinberg/VSTPlugins");
#elif JUCE_MAC
  add("/Library/Audio/Plug-Ins/VST3");
  add(home.getChildFile("Library/Audio/Plug-Ins/VST3").getFullPathName());
  add("/Library/Audio/Plug-Ins/VST");
  add(home.getChildFile("Library/Audio/Plug-Ins/VST").getFullPathName());
  add("/Library/Audio/Plug-Ins/Components");
#elif JUCE_LINUX
  add("/usr/lib/vst3");
  add("/usr/local/lib/vst3");
  add(home.getChildFile(".vst3").getFullPathName());
  add("/usr/lib/vst");
  add("/usr/local/lib/vst");
  add(home.getChildFile(".vst").getFullPathName());
#endif

  return paths;
}

std::vector<ScanEntry> CrossPlatformPluginHost::scan(
    const juce::FileSearchPath& additionalPaths,
    bool forceRescan) {
  auto paths = defaultSearchPaths();
  for (int i = 0; i < additionalPaths.getNumPaths(); ++i) {
    paths.addIfNotAlreadyThere(additionalPaths[i]);
  }

  std::vector<ScanEntry> failedEntries;
  for (int formatIndex = 0; formatIndex < formats_.getNumFormats(); ++formatIndex) {
    auto* format = formats_.getFormat(formatIndex);
    if (format == nullptr) continue;

    auto formatPaths = format->getDefaultLocationsToSearch();
    for (int i = 0; i < paths.getNumPaths(); ++i) {
      const auto path = paths[i];
      if (path.isDirectory()) formatPaths.addIfNotAlreadyThere(path);
    }

    juce::PluginDirectoryScanner scanner(
        knownPlugins_,
        *format,
        formatPaths,
        true,
        juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("garageband-native-plugin-scan-deadmanspedal"));

    juce::String current;
    while (scanner.scanNextFile(!forceRescan, current)) {
      // PluginDirectoryScanner adds successful descriptions to knownPlugins_.
    }
    for (const auto& failedFile : scanner.getFailedFiles()) {
      juce::PluginDescription description;
      description.name = juce::File(failedFile).getFileName();
      description.pluginFormatName = format->getName();
      description.fileOrIdentifier = failedFile;
      failedEntries.push_back({description, false, "Scan failed"});
    }
  }

  auto entries = std::move(failedEntries);
  const auto& descriptions = knownPlugins_.getTypes();
  entries.reserve(static_cast<size_t>(descriptions.size()));
  for (const auto& description : descriptions) {
    entries.push_back({description, false, "Discovered; instantiate validation not run"});
  }
  return entries;
}

std::unique_ptr<juce::XmlElement> CrossPlatformPluginHost::makePluginListXml() const {
  return knownPlugins_.createXml();
}

std::unique_ptr<juce::XmlElement> CrossPlatformPluginHost::makePluginStateXml(
    const PortablePluginId& id,
    juce::AudioProcessor& processor) {
  juce::MemoryBlock state;
  processor.getStateInformation(state);

  auto root = std::make_unique<juce::XmlElement>("PLUGIN");
  root->setAttribute("format", id.format);
  root->setAttribute("identifier", id.identifier);
  root->setAttribute("name", id.name);
  root->setAttribute("manufacturer", id.manufacturer);
  root->setAttribute("uid", id.uid);
  root->setAttribute("instrument", id.instrument);

  const auto encodedState = juce::Base64::toBase64(state.getData(), state.getSize());
  auto stateNode = std::make_unique<juce::XmlElement>("STATE_BASE64");
  stateNode->addTextElement(encodedState);
  root->addChildElement(stateNode.release());
  return root;
}

bool CrossPlatformPluginHost::restorePluginState(
    const juce::XmlElement& stateXml,
    juce::AudioProcessor& processor) {
  const auto* stateNode = stateXml.getChildByName("STATE_BASE64");
  if (stateNode == nullptr) return false;

  juce::MemoryOutputStream decoded;
  if (!juce::Base64::convertFromBase64(decoded, stateNode->getAllSubText())) return false;
  if (decoded.getDataSize() > static_cast<size_t>(std::numeric_limits<int>::max())) return false;

  processor.setStateInformation(
      decoded.getData(),
      static_cast<int>(decoded.getDataSize()));
  return true;
}

PortablePluginId CrossPlatformPluginHost::portableId(
    const juce::PluginDescription& description) {
  return {
      description.pluginFormatName,
      description.fileOrIdentifier,
      description.name,
      description.manufacturerName,
      description.uid,
      description.isInstrument,
  };
}

std::optional<juce::PluginDescription> CrossPlatformPluginHost::resolve(
    const PortablePluginId& id) const {
  const auto& descriptions = knownPlugins_.getTypes();
  const auto exact = std::find_if(
      descriptions.begin(), descriptions.end(), [&id](const auto& description) {
        return description.pluginFormatName == id.format &&
               (description.fileOrIdentifier == id.identifier ||
                (id.uid != 0 && description.uid == id.uid));
      });
  if (exact != descriptions.end()) return *exact;

  // AU projects can resolve to VST3 on Windows/Linux (and vice versa) by
  // identity. It intentionally does not imply state or preset compatibility.
  const auto fallback = std::find_if(
      descriptions.begin(), descriptions.end(), [&id](const auto& description) {
        const bool sourceIsPortableFormat =
            id.format.containsIgnoreCase("vst3") ||
            id.format.containsIgnoreCase("audiounit") ||
            id.format.equalsIgnoreCase("au");
        return sameIdentity(description, id) &&
               (description.pluginFormatName.equalsIgnoreCase(id.format) ||
                (sourceIsPortableFormat && isVst3(description)));
      });
  if (fallback != descriptions.end()) return *fallback;

  return std::nullopt;
}

PluginLoadResult CrossPlatformPluginHost::instantiate(
    const PortablePluginId& id,
    double sampleRate,
    int maximumBlockSize) {
  const auto description = resolve(id);
  if (!description) {
    return {nullptr, "Plugin was not found. Scan installed formats and verify the plugin architecture."};
  }

  juce::String error;
  auto instance = formats_.createPluginInstance(
      *description, sampleRate, maximumBlockSize, error);
  if (!instance) {
    return {nullptr, error.isNotEmpty() ? error : "The plugin failed to instantiate."};
  }

  return {std::move(instance), {}};
}

} // namespace daw::native
