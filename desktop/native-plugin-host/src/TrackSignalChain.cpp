#include "TrackSignalChain.h"

#include <algorithm>

namespace daw::native {

TrackSignalChain::~TrackSignalChain() {
  releaseResources();
}

void LatencyCompensator::prepare(int channels, int delaySamples) {
  channels_ = std::max(0, channels);
  delaySamples_ = std::max(0, delaySamples);
  const auto stride = static_cast<size_t>(delaySamples_);
  ring_.assign(static_cast<size_t>(channels_) * stride, 0.0f);
  writePosition_ = 0;
}

void LatencyCompensator::process(juce::AudioBuffer<float>& buffer) noexcept {
  if (delaySamples_ == 0 || channels_ == 0 || ring_.empty()) return;

  const int channels = std::min(channels_, buffer.getNumChannels());
  const int delay = delaySamples_;
  const int stride = delay;
  for (int channel = 0; channel < channels; ++channel) {
    auto* samples = buffer.getWritePointer(channel);
    auto* ring = ring_.data() + static_cast<size_t>(channel) * static_cast<size_t>(stride);
    int position = writePosition_;
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
      const float delayed = ring[position];
      ring[position] = samples[sample];
      samples[sample] = delayed;
      if (++position == stride) position = 0;
    }
  }

  writePosition_ = (writePosition_ + buffer.getNumSamples()) % stride;
}

void TrackSignalChain::addMidiEffect(std::unique_ptr<juce::AudioProcessor> processor) {
  if (processor == nullptr) return;
  if (prepared_) prepareProcessor(*processor);
  totalLatencySamples_ += processor->getLatencySamples();
  midiEffects_.push_back(std::move(processor));
  midiEffectBypassed_.push_back(std::make_unique<std::atomic_bool>(false));
}

void TrackSignalChain::setInstrument(std::unique_ptr<juce::AudioProcessor> processor) {
  if (processor && prepared_) prepareProcessor(*processor);
  if (instrument_) {
    totalLatencySamples_ -= instrument_->getLatencySamples();
    if (prepared_) instrument_->releaseResources();
  }
  instrument_ = std::move(processor);
  instrumentBypassed_.store(false, std::memory_order_relaxed);
  if (instrument_) totalLatencySamples_ += instrument_->getLatencySamples();
}

void TrackSignalChain::addAudioEffect(std::unique_ptr<juce::AudioProcessor> processor) {
  if (processor == nullptr) return;
  if (prepared_) prepareProcessor(*processor);
  totalLatencySamples_ += processor->getLatencySamples();
  audioEffects_.push_back(std::move(processor));
  audioEffectBypassed_.push_back(std::make_unique<std::atomic_bool>(false));
}

void TrackSignalChain::setBypassed(Stage stage, int index, bool bypassed) noexcept {
  switch (stage) {
    case Stage::midiEffect:
      if (index >= 0 && index < static_cast<int>(midiEffectBypassed_.size()))
        midiEffectBypassed_[static_cast<size_t>(index)]->store(
            bypassed, std::memory_order_relaxed);
      break;
    case Stage::instrument:
      if (index == 0 && instrument_)
        instrumentBypassed_.store(bypassed, std::memory_order_relaxed);
      break;
    case Stage::audioEffect:
      if (index >= 0 && index < static_cast<int>(audioEffectBypassed_.size()))
        audioEffectBypassed_[static_cast<size_t>(index)]->store(
            bypassed, std::memory_order_relaxed);
      break;
  }
}

bool TrackSignalChain::isBypassed(Stage stage, int index) const noexcept {
  switch (stage) {
    case Stage::midiEffect:
      return index >= 0 && index < static_cast<int>(midiEffectBypassed_.size()) &&
             midiEffectBypassed_[static_cast<size_t>(index)]->load(
                 std::memory_order_relaxed);
    case Stage::instrument:
      return index == 0 && instrument_ &&
             instrumentBypassed_.load(std::memory_order_relaxed);
    case Stage::audioEffect:
      return index >= 0 && index < static_cast<int>(audioEffectBypassed_.size()) &&
             audioEffectBypassed_[static_cast<size_t>(index)]->load(
                 std::memory_order_relaxed);
  }
  return false;
}

int TrackSignalChain::midiEffectCount() const noexcept {
  return static_cast<int>(midiEffects_.size());
}

int TrackSignalChain::audioEffectCount() const noexcept {
  return static_cast<int>(audioEffects_.size());
}

juce::AudioProcessor* TrackSignalChain::midiEffectAt(int index) const noexcept {
  return index >= 0 && index < static_cast<int>(midiEffects_.size())
             ? midiEffects_[static_cast<size_t>(index)].get()
             : nullptr;
}

juce::AudioProcessor* TrackSignalChain::audioEffectAt(int index) const noexcept {
  return index >= 0 && index < static_cast<int>(audioEffects_.size())
             ? audioEffects_[static_cast<size_t>(index)].get()
             : nullptr;
}

void TrackSignalChain::prepareToPlay(
    double sampleRate,
    int maximumBlockSize,
    int maximumChannels) {
  if (prepared_) releaseResources();
  sampleRate_ = sampleRate;
  maximumBlockSize_ = std::max(1, maximumBlockSize);
  maximumChannels_ = std::clamp(maximumChannels, 1, 64);
  midiScratch_.setSize(maximumChannels_, maximumBlockSize_, false, true, true);

  totalLatencySamples_ = 0;
  for (auto& processor : midiEffects_) {
    prepareProcessor(*processor);
    totalLatencySamples_ += processor->getLatencySamples();
  }
  if (instrument_) {
    prepareProcessor(*instrument_);
    totalLatencySamples_ += instrument_->getLatencySamples();
  }
  for (auto& processor : audioEffects_) {
    prepareProcessor(*processor);
    totalLatencySamples_ += processor->getLatencySamples();
  }
  prepared_ = true;
}

void TrackSignalChain::releaseResources() noexcept {
  if (!prepared_) return;
  for (auto& processor : midiEffects_) processor->releaseResources();
  if (instrument_) instrument_->releaseResources();
  for (auto& processor : audioEffects_) processor->releaseResources();
  prepared_ = false;
}

void TrackSignalChain::setPlayHead(juce::AudioPlayHead* playHead) noexcept {
  for (auto& processor : midiEffects_) processor->setPlayHead(playHead);
  if (instrument_) instrument_->setPlayHead(playHead);
  for (auto& processor : audioEffects_) processor->setPlayHead(playHead);
}

bool TrackSignalChain::enableInstrumentOutputBus(int busIndex) {
  if (!instrument_ || busIndex < 0 || busIndex >= instrument_->getBusCount(false)) return false;
  auto* bus = instrument_->getBus(false, busIndex);
  if (bus == nullptr) return false;
  bus->enable(true);
  return bus->isEnabled();
}

void TrackSignalChain::prepareProcessor(juce::AudioProcessor& processor) {
  processor.setRateAndBufferSizeDetails(sampleRate_, maximumBlockSize_);
  processor.prepareToPlay(sampleRate_, maximumBlockSize_);
}

bool TrackSignalChain::processMidiEffects(juce::MidiBuffer& midi, int blockSize) {
  jassert(supportsBlockSize(blockSize));
  if (!prepared_ || !supportsBlockSize(blockSize)) return false;
  for (size_t index = 0; index < midiEffects_.size(); ++index) {
    if (midiEffectBypassed_[index]->load(std::memory_order_relaxed)) continue;
    midiScratch_.setSize(maximumChannels_, blockSize, false, false, true);
    midiScratch_.clear();
    midiEffects_[index]->processBlock(midiScratch_, midi);
  }
  return true;
}

bool TrackSignalChain::processMidiInstrument(
    juce::AudioBuffer<float>& output,
    juce::MidiBuffer& midi) {
  if (!processMidiEffects(midi, output.getNumSamples())) return false;
  if (instrument_ && !instrumentBypassed_.load(std::memory_order_relaxed)) {
    instrument_->processBlock(output, midi);
  } else {
    output.clear();
  }
  return processAudioEffects(output, midi);
}

bool TrackSignalChain::processAudioEffects(
    juce::AudioBuffer<float>& audio,
    juce::MidiBuffer& midi) {
  jassert(supportsBlockSize(audio.getNumSamples()));
  if (!prepared_ || !supportsBlockSize(audio.getNumSamples())) return false;
  for (size_t index = 0; index < audioEffects_.size(); ++index) {
    if (!audioEffectBypassed_[index]->load(std::memory_order_relaxed))
      audioEffects_[index]->processBlock(audio, midi);
  }
  compensation_.process(audio);
  return true;
}

int TrackSignalChain::pluginLatencySamples() const noexcept {
  return totalLatencySamples_;
}

void TrackSignalChain::setMixerCompensationDelay(int samples) {
  compensation_.prepare(maximumChannels_, std::max(0, samples));
}

int TrackSignalChain::compensateParallelPaths(
    const std::vector<TrackSignalChain*>& paths) {
  int maximumLatency = 0;
  for (const auto* path : paths) {
    if (path != nullptr) maximumLatency = std::max(maximumLatency, path->pluginLatencySamples());
  }
  for (auto* path : paths) {
    if (path != nullptr) {
      path->setMixerCompensationDelay(maximumLatency - path->pluginLatencySamples());
    }
  }
  return maximumLatency;
}

std::vector<OutputBusInfo> TrackSignalChain::instrumentOutputBuses() const {
  std::vector<OutputBusInfo> result;
  if (!instrument_) return result;

  const int buses = instrument_->getBusCount(false);
  result.reserve(static_cast<size_t>(buses));
  for (int index = 0; index < buses; ++index) {
    auto* bus = instrument_->getBus(false, index);
    if (bus == nullptr || !bus->isEnabled()) continue;
    const auto channels = bus->getCurrentLayout().size();
    if (channels <= 0) continue;
    result.push_back({index, bus->getName(), channels});
  }
  return result;
}

} // namespace daw::native
