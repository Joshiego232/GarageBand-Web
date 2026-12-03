#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>
#include <vector>

namespace daw::native {

struct OutputBusInfo {
  int busIndex = 0;
  juce::String name;
  int channels = 0;
};

class LatencyCompensator final {
public:
  void prepare(int channels, int delaySamples);
  void process(juce::AudioBuffer<float>& buffer) noexcept;
  int delaySamples() const noexcept { return delaySamples_; }

private:
  std::vector<float> ring_;
  int channels_ = 0;
  int delaySamples_ = 0;
  int writePosition_ = 0;
};

class TrackSignalChain final {
public:
  enum class Stage { midiEffect, instrument, audioEffect };

  TrackSignalChain() = default;
  ~TrackSignalChain();

  TrackSignalChain(const TrackSignalChain&) = delete;
  TrackSignalChain& operator=(const TrackSignalChain&) = delete;

  // Graph mutation and prepareToPlay must happen off the audio callback, before
  // playback. Do not mutate this chain concurrently with processBlock.
  void addMidiEffect(std::unique_ptr<juce::AudioProcessor> processor);
  void setInstrument(std::unique_ptr<juce::AudioProcessor> processor);
  void addAudioEffect(std::unique_ptr<juce::AudioProcessor> processor);
  void setBypassed(Stage stage, int index, bool bypassed) noexcept;
  bool isBypassed(Stage stage, int index) const noexcept;
  int midiEffectCount() const noexcept;
  int audioEffectCount() const noexcept;
  juce::AudioProcessor* midiEffectAt(int index) const noexcept;
  juce::AudioProcessor* instrument() const noexcept { return instrument_.get(); }
  juce::AudioProcessor* audioEffectAt(int index) const noexcept;
  void prepareToPlay(double sampleRate, int maximumBlockSize, int maximumChannels = 64);
  void releaseResources() noexcept;
  bool supportsBlockSize(int samples) const noexcept {
    return samples >= 0 && samples <= maximumBlockSize_;
  }
  void setPlayHead(juce::AudioPlayHead* playHead) noexcept;
  bool enableInstrumentOutputBus(int busIndex);

  // The host must split oversized callbacks into prepared-size chunks and
  // reserve MIDI event capacity before this call.
  // MIDI tracks: MIDI FX -> instrument -> audio FX. Audio tracks call
  // processAudioEffects with their input buffer and MIDI buffer.
  bool processMidiInstrument(
      juce::AudioBuffer<float>& output,
      juce::MidiBuffer& midi);
  bool processAudioEffects(
      juce::AudioBuffer<float>& audio,
      juce::MidiBuffer& midi);

  int pluginLatencySamples() const noexcept;
  void setMixerCompensationDelay(int samples);
  static int compensateParallelPaths(const std::vector<TrackSignalChain*>& paths);
  std::vector<OutputBusInfo> instrumentOutputBuses() const;

private:
  void prepareProcessor(juce::AudioProcessor& processor);
  bool processMidiEffects(juce::MidiBuffer& midi, int blockSize);

  std::vector<std::unique_ptr<juce::AudioProcessor>> midiEffects_;
  std::vector<std::unique_ptr<std::atomic_bool>> midiEffectBypassed_;
  std::unique_ptr<juce::AudioProcessor> instrument_;
  std::atomic_bool instrumentBypassed_{false};
  std::vector<std::unique_ptr<juce::AudioProcessor>> audioEffects_;
  std::vector<std::unique_ptr<std::atomic_bool>> audioEffectBypassed_;
  juce::AudioBuffer<float> midiScratch_;
  LatencyCompensator compensation_;
  double sampleRate_ = 0.0;
  int maximumBlockSize_ = 0;
  int maximumChannels_ = 0;
  int totalLatencySamples_ = 0;
  bool prepared_ = false;
};

} // namespace daw::native
