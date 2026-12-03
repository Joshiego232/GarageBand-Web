#include "CrossPlatformPluginHost.h"
#include "NativeHostUI.h"
#include "TrackSignalChain.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace daw::native {
namespace {

constexpr int maximumPluginBlockSize = 8192;
constexpr int stereoChannels = 2;
constexpr auto background = juce::Colour(0xff1e1e1e);
constexpr auto panel = juce::Colour(0xff282828);
constexpr auto text = juce::Colour(0xffe6e6e6);
constexpr auto muted = juce::Colour(0xff9a9a9a);

struct RawMidiEvent {
  std::array<uint8_t, 3> bytes{};
  uint8_t size = 0;
};

class MidiEventQueue final {
public:
  static constexpr size_t capacity = 2048;
  static_assert(std::atomic<uint32_t>::is_always_lock_free,
                "The real-time MIDI queue requires lock-free 32-bit atomics.");

  // Per-slot sequence numbers make MIDI/device and keyboard producers lock-free.
  MidiEventQueue() {
    for (size_t index = 0; index < capacity; ++index)
      slots_[index].sequence.store(static_cast<uint32_t>(index),
                                   std::memory_order_relaxed);
  }

  bool push(const uint8_t* bytes, int size) noexcept {
    if (bytes == nullptr || size <= 0 || size > 3) return false;
    uint32_t position = enqueuePosition_.load(std::memory_order_relaxed);
    Slot* slot = nullptr;
    for (;;) {
      slot = &slots_[position & (capacity - 1)];
      const auto sequence = slot->sequence.load(std::memory_order_acquire);
      const auto difference = static_cast<int32_t>(sequence - position);
      if (difference == 0) {
        if (enqueuePosition_.compare_exchange_weak(
                position, position + 1, std::memory_order_relaxed))
          break;
      } else if (difference < 0) {
        return false;
      } else {
        position = enqueuePosition_.load(std::memory_order_relaxed);
      }
    }

    for (int index = 0; index < size; ++index)
      slot->event.bytes[static_cast<size_t>(index)] = bytes[index];
    slot->event.size = static_cast<uint8_t>(size);
    slot->sequence.store(position + 1, std::memory_order_release);
    return true;
  }

  bool pop(RawMidiEvent& event) noexcept {
    uint32_t position = dequeuePosition_.load(std::memory_order_relaxed);
    Slot* slot = nullptr;
    for (;;) {
      slot = &slots_[position & (capacity - 1)];
      const auto sequence = slot->sequence.load(std::memory_order_acquire);
      const auto difference = static_cast<int32_t>(sequence - (position + 1));
      if (difference == 0) {
        if (dequeuePosition_.compare_exchange_weak(
                position, position + 1, std::memory_order_relaxed))
          break;
      } else if (difference < 0) {
        return false;
      } else {
        position = dequeuePosition_.load(std::memory_order_relaxed);
      }
    }

    event = slot->event;
    slot->sequence.store(static_cast<uint32_t>(position + capacity),
                         std::memory_order_release);
    return true;
  }

private:
  struct Slot {
    std::atomic<uint32_t> sequence{0};
    RawMidiEvent event;
  };

  std::array<Slot, capacity> slots_{};
  std::atomic<uint32_t> enqueuePosition_{0};
  std::atomic<uint32_t> dequeuePosition_{0};
};

enum class InsertTarget {
  instrument = 1,
  midiEffect,
  instrumentEffect,
  audioInputEffect,
  masterEffect
};

class HostMainComponent final : public juce::Component,
                                private juce::AudioIODeviceCallback,
                                private juce::MidiInputCallback,
                                private juce::MidiKeyboardState::Listener,
                                private juce::Timer {
public:
  HostMainComponent()
      : host_(std::make_shared<CrossPlatformPluginHost>()),
        keyboard_(keyboardState_, juce::MidiKeyboardComponent::horizontalKeyboard) {
    target_.addItem("Instrument", static_cast<int>(InsertTarget::instrument));
    target_.addItem("MIDI FX", static_cast<int>(InsertTarget::midiEffect));
    target_.addItem("Instrument FX", static_cast<int>(InsertTarget::instrumentEffect));
    target_.addItem("Audio Input FX", static_cast<int>(InsertTarget::audioInputEffect));
    target_.addItem("Master FX", static_cast<int>(InsertTarget::masterEffect));
    target_.setSelectedId(static_cast<int>(InsertTarget::instrument));
    addAndMakeVisible(target_);

    settingsButton_.setButtonText("Audio / MIDI Settings");
    settingsButton_.onClick = [this] { showDeviceSettings(); };
    addAndMakeVisible(settingsButton_);

    status_.setColour(juce::Label::textColourId, muted);
    status_.setText("Scanning installed plug-ins...", juce::dontSendNotification);
    addAndMakeVisible(status_);

    keyboard_.setColour(juce::MidiKeyboardComponent::whiteNoteColourId,
                        juce::Colours::white);
    keyboard_.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId,
                        juce::Colour(0xff0a84ff));
    keyboard_.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId,
                        juce::Colour(0xff4a90e2));
    keyboardState_.addListener(this);
    addAndMakeVisible(keyboard_);

    rackViewport_.setViewedComponent(&rackRows_, false);
    rackViewport_.setScrollBarsShown(true, false);
    rackViewport_.setColour(juce::ListBox::backgroundColourId, panel);
    addAndMakeVisible(rackViewport_);

    manager_.setScanCallback([this] { startScan(true); });
    manager_.setAddPluginCallback(
        [this](const juce::PluginDescription& description) {
          loadPlugin(description, static_cast<InsertTarget>(target_.getSelectedId()));
        });
    addAndMakeVisible(manager_);

    const auto deviceError = deviceManager_.initialise(2, 2, nullptr, true);
    deviceManager_.addAudioCallback(this);
    deviceManager_.addMidiInputDeviceCallback({}, this);
    if (deviceError.isNotEmpty())
      status_.setText("Audio device: " + deviceError, juce::dontSendNotification);

    startTimerHz(5);
    startScan(true);
    setSize(1180, 780);
  }

  ~HostMainComponent() override {
    deviceManager_.removeAudioCallback(this);
    deviceManager_.removeMidiInputDeviceCallback({}, this);
    keyboardState_.removeListener(this);
    deviceManager_.closeAudioDevice();
    instrumentChain_.releaseResources();
    inputChain_.releaseResources();
    masterChain_.releaseResources();
  }

  void resized() override {
    auto area = getLocalBounds().reduced(12);
    auto toolbar = area.removeFromTop(34);
    target_.setBounds(toolbar.removeFromLeft(200));
    toolbar.removeFromLeft(8);
    settingsButton_.setBounds(toolbar.removeFromLeft(170));
    status_.setBounds(toolbar.reduced(8, 0));
    area.removeFromTop(8);

    const int rackHeight = juce::jlimit(130, 210, area.getHeight() / 4);
    rackViewport_.setBounds(area.removeFromTop(rackHeight));
    area.removeFromTop(6);
    keyboard_.setBounds(area.removeFromTop(76));
    area.removeFromTop(8);
    manager_.setBounds(area);
    rackRows_.setSize(rackViewport_.getWidth() - 16, rackContentHeight_);
  }

private:
  void startScan(bool forceRescan) {
    if (scanRunning_.exchange(true, std::memory_order_relaxed)) return;
    manager_.setScanning(true);
    status_.setText("Scanning installed plug-ins...", juce::dontSendNotification);
    juce::Component::SafePointer<PluginManagerComponent> safeManager(&manager_);
    juce::Component::SafePointer<HostMainComponent> safeHost(this);
    auto host = host_;
    juce::Thread::launch([host, safeManager, safeHost, forceRescan] {
      auto entries = host->scan({}, forceRescan);
      juce::MessageManager::callAsync(
          [safeManager, safeHost, entries = std::move(entries)]() mutable {
            if (safeManager != nullptr) safeManager->setEntries(std::move(entries));
            if (safeManager != nullptr) safeManager->setScanning(false);
            if (safeHost != nullptr) {
              safeHost->scanRunning_.store(false, std::memory_order_relaxed);
              safeHost->status_.setText("Plug-in scan complete", juce::dontSendNotification);
            }
          });
    });
  }

  void loadPlugin(const juce::PluginDescription& description, InsertTarget target) {
    const bool targetNeedsInstrument = target == InsertTarget::instrument;
    if (description.isInstrument != targetNeedsInstrument) {
      status_.setText(targetNeedsInstrument
                          ? "Choose an instrument plug-in for the Instrument slot."
                          : "Choose an effect plug-in for this insert slot.",
                      juce::dontSendNotification);
      return;
    }

    const auto id = CrossPlatformPluginHost::portableId(description);
    const double sampleRate = deviceManager_.getCurrentAudioDevice() != nullptr
                                  ? deviceManager_.getCurrentAudioDevice()->getCurrentSampleRate()
                                  : 44100.0;
    status_.setText("Loading " + description.name + "...", juce::dontSendNotification);

    auto host = host_;
    juce::Component::SafePointer<HostMainComponent> safeHost(this);
    juce::Thread::launch([host, safeHost, id, target, sampleRate] {
      auto result = std::make_shared<PluginLoadResult>(
          host->instantiate(id, sampleRate, maximumPluginBlockSize));
      juce::MessageManager::callAsync([safeHost, result, target] {
        if (safeHost != nullptr) safeHost->finishPluginLoad(*result, target);
      });
    });
  }

  void finishPluginLoad(PluginLoadResult& result, InsertTarget target) {
    if (!result) {
      status_.setText("Could not load plug-in: " + result.error, juce::dontSendNotification);
      return;
    }

    if (target == InsertTarget::midiEffect &&
        (!result.instance->acceptsMidi() || !result.instance->producesMidi())) {
      status_.setText("This plug-in does not expose a MIDI-effect input/output.",
                      juce::dontSendNotification);
      return;
    }

    deviceManager_.removeAudioCallback(this);
    instrumentChain_.releaseResources();
    inputChain_.releaseResources();
    masterChain_.releaseResources();

    if (target == InsertTarget::instrument) editors_.clear();
    auto* loadedProcessor = result.instance.get();
    switch (target) {
      case InsertTarget::instrument:
        instrumentChain_.setInstrument(std::move(result.instance));
        break;
      case InsertTarget::midiEffect:
        instrumentChain_.addMidiEffect(std::move(result.instance));
        break;
      case InsertTarget::instrumentEffect:
        instrumentChain_.addAudioEffect(std::move(result.instance));
        break;
      case InsertTarget::audioInputEffect:
        inputChain_.addAudioEffect(std::move(result.instance));
        break;
      case InsertTarget::masterEffect:
        masterChain_.addAudioEffect(std::move(result.instance));
        break;
    }
    deviceManager_.addAudioCallback(this);
    rebuildRack();
    openEditor(*loadedProcessor, target);
    status_.setText("Loaded " + loadedProcessor->getName(), juce::dontSendNotification);
  }

  TrackSignalChain& chainFor(InsertTarget target) {
    switch (target) {
      case InsertTarget::audioInputEffect: return inputChain_;
      case InsertTarget::masterEffect: return masterChain_;
      default: return instrumentChain_;
    }
  }

  void openEditor(juce::AudioProcessor& processor, InsertTarget target) {
    auto& chain = chainFor(target);
    const auto stage = target == InsertTarget::instrument
                           ? TrackSignalChain::Stage::instrument
                           : target == InsertTarget::midiEffect
                                 ? TrackSignalChain::Stage::midiEffect
                                 : TrackSignalChain::Stage::audioEffect;
    int index = 0;
    if (stage == TrackSignalChain::Stage::midiEffect) {
      for (; index < chain.midiEffectCount(); ++index)
        if (chain.midiEffectAt(index) == &processor) break;
    } else if (stage == TrackSignalChain::Stage::audioEffect) {
      for (; index < chain.audioEffectCount(); ++index)
        if (chain.audioEffectAt(index) == &processor) break;
    }

    auto* chainPointer = &chain;
    const bool bypassed = chain.isBypassed(stage, index);
    auto window = std::make_unique<PluginEditorWindow>(
        processor,
        [chainPointer, stage, index](bool isBypassed) {
          chainPointer->setBypassed(stage, index, isBypassed);
        },
        {},
        {},
        bypassed);
    window->setVisible(true);
    editors_.push_back(std::move(window));
  }

  void rebuildRack() {
    rackRows_.removeAllChildren();
    rackLabels_.clear();
    slots_.clear();
    rackContentHeight_ = 8;
    const int rowWidth = std::max(200, rackViewport_.getWidth() - 32);

    const auto addLabel = [this, rowWidth](const juce::String& value) {
      auto label = std::make_unique<juce::Label>();
      label->setText(value, juce::dontSendNotification);
      label->setColour(juce::Label::textColourId, text);
      label->setFont(juce::Font(14.0f, juce::Font::bold));
      label->setBounds(8, rackContentHeight_, rowWidth, 24);
      rackRows_.addAndMakeVisible(label.get());
      rackContentHeight_ += 25;
      rackLabels_.push_back(std::move(label));
    };

    const auto addSlot = [this, rowWidth](juce::AudioProcessor* processor,
                                           PluginSlotKind kind,
                                           TrackSignalChain& chain,
                                           TrackSignalChain::Stage stage,
                                           int index,
                                           InsertTarget target) {
      if (processor == nullptr) return;
      auto slot = std::make_unique<PluginSlotComponent>(
          processor->getName(),
          kind,
          [&chain, stage, index](bool bypassed) { chain.setBypassed(stage, index, bypassed); },
          [this, processor, target] { openEditor(*processor, target); },
          [this, target] { target_.setSelectedId(static_cast<int>(target)); },
          chain.isBypassed(stage, index));
      slot->setBounds(8, rackContentHeight_, rowWidth, 30);
      rackRows_.addAndMakeVisible(slot.get());
      rackContentHeight_ += 32;
      slots_.push_back(std::move(slot));
    };

    addLabel("INSTRUMENT TRACK");
    if (instrumentChain_.instrument() == nullptr) {
      addLabel("Select an instrument plug-in above, then press Add.");
    } else {
      addSlot(instrumentChain_.instrument(), PluginSlotKind::instrument,
              instrumentChain_, TrackSignalChain::Stage::instrument, 0,
              InsertTarget::instrument);
    }
    addLabel("MIDI EFFECTS");
    for (int i = 0; i < instrumentChain_.midiEffectCount(); ++i)
      addSlot(instrumentChain_.midiEffectAt(i), PluginSlotKind::midiEffect,
              instrumentChain_, TrackSignalChain::Stage::midiEffect, i,
              InsertTarget::midiEffect);
    addLabel("INSTRUMENT AUDIO EFFECTS");
    for (int i = 0; i < instrumentChain_.audioEffectCount(); ++i)
      addSlot(instrumentChain_.audioEffectAt(i), PluginSlotKind::audioEffect,
              instrumentChain_, TrackSignalChain::Stage::audioEffect, i,
              InsertTarget::instrumentEffect);
    addLabel("AUDIO INPUT EFFECTS");
    for (int i = 0; i < inputChain_.audioEffectCount(); ++i)
      addSlot(inputChain_.audioEffectAt(i), PluginSlotKind::audioEffect,
              inputChain_, TrackSignalChain::Stage::audioEffect, i,
              InsertTarget::audioInputEffect);
    addLabel("MASTER EFFECTS");
    for (int i = 0; i < masterChain_.audioEffectCount(); ++i)
      addSlot(masterChain_.audioEffectAt(i), PluginSlotKind::audioEffect,
              masterChain_, TrackSignalChain::Stage::audioEffect, i,
              InsertTarget::masterEffect);

    rackContentHeight_ += 8;
    rackRows_.setSize(rowWidth, rackContentHeight_);
    rackViewport_.setViewPosition(0, 0);
  }

  void showDeviceSettings() {
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Audio / MIDI Settings";
    options.dialogBackgroundColour = panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.content.setOwned(new juce::AudioDeviceSelectorComponent(
        deviceManager_, 0, 2, 1, 2, true, false, true, true));
    options.launchAsync();
  }

  void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
    const auto sampleRate = device->getCurrentSampleRate();
    const auto blockSize = juce::jlimit(64, maximumPluginBlockSize,
                                        device->getCurrentBufferSizeSamples());
    instrumentScratch_.setSize(stereoChannels, maximumPluginBlockSize, false, false, true);
    inputScratch_.setSize(stereoChannels, maximumPluginBlockSize, false, false, true);
    masterScratch_.setSize(stereoChannels, maximumPluginBlockSize, false, false, true);
    midiBuffer_.ensureSize(65536);
    instrumentChain_.prepareToPlay(sampleRate, maximumPluginBlockSize, stereoChannels);
    inputChain_.prepareToPlay(sampleRate, maximumPluginBlockSize, stereoChannels);
    masterChain_.prepareToPlay(sampleRate, maximumPluginBlockSize, stereoChannels);
    currentBlockSize_ = blockSize;
  }

  void timerCallback() override {
    if (oversizedBlockObserved_.exchange(false, std::memory_order_relaxed))
      status_.setText("Audio block exceeded the 8192-sample host limit; output was muted.",
                      juce::dontSendNotification);
    if (midiInputRejected_.exchange(false, std::memory_order_relaxed))
      status_.setText("MIDI event queue full or unsupported message; event dropped.",
                      juce::dontSendNotification);
  }

  void audioDeviceStopped() override {
    instrumentChain_.releaseResources();
    inputChain_.releaseResources();
    masterChain_.releaseResources();
    currentBlockSize_ = 0;
  }

  void audioDeviceIOCallbackWithContext(
      const float* const* inputChannelData,
      int numInputChannels,
      float* const* outputChannelData,
      int numOutputChannels,
      int numSamples,
      const juce::AudioIODeviceCallbackContext&) override {
    for (int channel = 0; channel < numOutputChannels; ++channel)
      if (outputChannelData[channel] != nullptr)
        juce::FloatVectorOperations::clear(outputChannelData[channel], numSamples);

    if (numSamples <= 0 || currentBlockSize_ <= 0 || numOutputChannels <= 0) return;
    if (numSamples > maximumPluginBlockSize) {
      oversizedBlockObserved_.store(true, std::memory_order_relaxed);
      return;
    }

    midiBuffer_.clear();
    RawMidiEvent midiEvent;
    for (size_t count = 0;
         count < MidiEventQueue::capacity && midiEventQueue_.pop(midiEvent);
         ++count)
      midiBuffer_.addEvent(midiEvent.bytes.data(), midiEvent.size, 0);

    float* instrumentPointers[stereoChannels] = {
        instrumentScratch_.getWritePointer(0), instrumentScratch_.getWritePointer(1)};
    float* inputPointers[stereoChannels] = {
        inputScratch_.getWritePointer(0), inputScratch_.getWritePointer(1)};
    float* masterPointers[stereoChannels] = {
        masterScratch_.getWritePointer(0), masterScratch_.getWritePointer(1)};
    juce::AudioBuffer<float> instrumentBlock(instrumentPointers, stereoChannels, numSamples);
    juce::AudioBuffer<float> inputBlock(inputPointers, stereoChannels, numSamples);
    juce::AudioBuffer<float> masterBlock(masterPointers, stereoChannels, numSamples);

    for (int channel = 0; channel < stereoChannels; ++channel) {
      auto* input = inputScratch_.getWritePointer(channel);
      if (channel < numInputChannels && inputChannelData[channel] != nullptr)
        juce::FloatVectorOperations::copy(input, inputChannelData[channel], numSamples);
      else
        juce::FloatVectorOperations::clear(input, numSamples);
    }

    instrumentBlock.clear();
    inputChain_.processAudioEffects(inputBlock, midiBuffer_);
    instrumentChain_.processMidiInstrument(instrumentBlock, midiBuffer_);
    masterBlock.copyFrom(0, 0, inputBlock, 0, 0, numSamples);
    masterBlock.copyFrom(1, 0, inputBlock, 1, 0, numSamples);
    masterBlock.addFrom(0, 0, instrumentBlock, 0, 0, numSamples);
    masterBlock.addFrom(1, 0, instrumentBlock, 1, 0, numSamples);
    masterChain_.processAudioEffects(masterBlock, midiBuffer_);

    for (int channel = 0; channel < numOutputChannels; ++channel) {
      if (outputChannelData[channel] != nullptr)
        juce::FloatVectorOperations::copy(
            outputChannelData[channel],
            masterScratch_.getReadPointer(channel % stereoChannels),
            numSamples);
    }
  }

  void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override {
    enqueueMidiMessage(message);
  }

  void handleNoteOn(
      juce::MidiKeyboardState*,
      int channel,
      int note,
      float velocity) override {
    enqueueMidiMessage(juce::MidiMessage::noteOn(channel, note, velocity));
  }

  void handleNoteOff(
      juce::MidiKeyboardState*,
      int channel,
      int note,
      float velocity) override {
    enqueueMidiMessage(juce::MidiMessage::noteOff(channel, note, velocity));
  }

  void enqueueMidiMessage(const juce::MidiMessage& message) noexcept {
    if (!midiEventQueue_.push(message.getRawData(), message.getRawDataSize()))
      midiInputRejected_.store(true, std::memory_order_relaxed);
  }

  std::shared_ptr<CrossPlatformPluginHost> host_;
  TrackSignalChain instrumentChain_;
  TrackSignalChain inputChain_;
  TrackSignalChain masterChain_;
  juce::AudioDeviceManager deviceManager_;
  juce::MidiKeyboardState keyboardState_;
  juce::MidiKeyboardComponent keyboard_;
  juce::AudioBuffer<float> instrumentScratch_;
  juce::AudioBuffer<float> inputScratch_;
  juce::AudioBuffer<float> masterScratch_;
  juce::MidiBuffer midiBuffer_;
  MidiEventQueue midiEventQueue_;
  juce::ComboBox target_;
  juce::TextButton settingsButton_{"Audio / MIDI Settings"};
  juce::Label status_;
  juce::Viewport rackViewport_;
  juce::Component rackRows_;
  PluginManagerComponent manager_;
  std::vector<std::unique_ptr<juce::Label>> rackLabels_;
  std::vector<std::unique_ptr<PluginSlotComponent>> slots_;
  std::vector<std::unique_ptr<PluginEditorWindow>> editors_;
  int rackContentHeight_ = 0;
  int currentBlockSize_ = 0;
  std::atomic_bool scanRunning_{false};
  std::atomic_bool oversizedBlockObserved_{false};
  std::atomic_bool midiInputRejected_{false};
};

class HostMainWindow final : public juce::DocumentWindow {
public:
  explicit HostMainWindow(juce::String name)
      : juce::DocumentWindow(
            std::move(name),
            panel,
            juce::DocumentWindow::allButtons) {
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    setContentOwned(new HostMainComponent(), true);
    centreWithSize(1180, 780);
    setVisible(true);
  }

  void closeButtonPressed() override {
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
  }
};

class NativePluginHostApplication final : public juce::JUCEApplication {
public:
  const juce::String getApplicationName() override {
    return "GarageBand Native Plugin Host";
  }
  const juce::String getApplicationVersion() override { return "0.2.0"; }

  void initialise(const juce::String&) override {
    lookAndFeel_ = std::make_unique<DarkHostLookAndFeel>();
    juce::LookAndFeel::setDefaultLookAndFeel(lookAndFeel_.get());
    window_ = std::make_unique<HostMainWindow>(getApplicationName());
  }

  void shutdown() override {
    window_.reset();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    lookAndFeel_.reset();
  }

  void systemRequestedQuit() override { quit(); }

private:
  std::unique_ptr<DarkHostLookAndFeel> lookAndFeel_;
  std::unique_ptr<HostMainWindow> window_;
};

} // namespace
} // namespace daw::native

START_JUCE_APPLICATION(daw::native::NativePluginHostApplication)
