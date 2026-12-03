#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace daw::native {

struct PortablePluginId {
  juce::String format;
  juce::String identifier;
  juce::String name;
  juce::String manufacturer;
  int uid = 0;
  bool instrument = false;
};

struct ScanEntry {
  juce::PluginDescription description;
  bool validated = false;
  juce::String validationMessage;
};

struct PluginLoadResult {
  std::unique_ptr<juce::AudioPluginInstance> instance;
  juce::String error;

  explicit operator bool() const noexcept { return instance != nullptr; }
};

class CrossPlatformPluginHost final {
public:
  CrossPlatformPluginHost();
  ~CrossPlatformPluginHost() = default;

  CrossPlatformPluginHost(const CrossPlatformPluginHost&) = delete;
  CrossPlatformPluginHost& operator=(const CrossPlatformPluginHost&) = delete;

  static juce::StringArray supportedFormats();
  static juce::FileSearchPath defaultSearchPaths();

  // Call scans from a worker thread. Publish/copy the resulting catalog to UI
  // code on the message thread; do not invoke scanning during audio playback.
  std::vector<ScanEntry> scan(
      const juce::FileSearchPath& additionalPaths = {},
      bool forceRescan = false);
  const juce::KnownPluginList& knownPlugins() const noexcept { return knownPlugins_; }
  std::unique_ptr<juce::XmlElement> makePluginListXml() const;
  static std::unique_ptr<juce::XmlElement> makePluginStateXml(
      const PortablePluginId& id,
      juce::AudioProcessor& processor);
  static bool restorePluginState(
      const juce::XmlElement& stateXml,
      juce::AudioProcessor& processor);

  std::optional<juce::PluginDescription> resolve(const PortablePluginId& id) const;
  // Instantiate off the audio callback (and off the UI thread for heavy
  // plugins). AUv3 requires asynchronous instantiation and is not included in
  // this synchronous JUCE adapter.
  PluginLoadResult instantiate(
      const PortablePluginId& id,
      double sampleRate,
      int maximumBlockSize);

  static PortablePluginId portableId(const juce::PluginDescription& description);

private:
  juce::AudioPluginFormatManager formats_;
  juce::KnownPluginList knownPlugins_;
};

} // namespace daw::native
