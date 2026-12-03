#pragma once

#include "CrossPlatformPluginHost.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>
#include <memory>
#include <vector>

namespace daw::native {

class DarkHostLookAndFeel final : public juce::LookAndFeel_V4 {
public:
  DarkHostLookAndFeel();
};

class PluginManagerComponent final : public juce::Component,
                                    private juce::TableListBoxModel {
public:
  using AddPlugin = std::function<void(const juce::PluginDescription&)>;

  PluginManagerComponent();
  void setEntries(std::vector<ScanEntry> entries);
  void setScanning(bool scanning);
  void setScanCallback(std::function<void()> callback);
  void setAddPluginCallback(AddPlugin callback);
  void resized() override;
  void paint(juce::Graphics& graphics) override;

private:
  int getNumRows() override;
  void paintRowBackground(
      juce::Graphics& graphics,
      int rowNumber,
      int width,
      int height,
      bool rowIsSelected) override;
  void paintCell(
      juce::Graphics& graphics,
      int rowNumber,
      int columnId,
      int width,
      int height,
      bool rowIsSelected) override;
  void cellClicked(
      int rowNumber,
      int columnId,
      const juce::MouseEvent& event) override;
  void rebuildVisibleRows();

  juce::Label title_;
  juce::TextEditor search_;
  juce::TextButton scanButton_{"Full Rescan"};
  juce::TableListBox table_{"Plugins", this};
  std::vector<ScanEntry> entries_;
  std::vector<size_t> visibleRows_;
  std::function<void()> scanCallback_;
  AddPlugin addPlugin_;
};

enum class PluginSlotKind { midiEffect, instrument, audioEffect };

class PluginSlotComponent final : public juce::Component {
public:
  PluginSlotComponent(
      juce::String name,
      PluginSlotKind kind,
      std::function<void(bool)> bypass,
      std::function<void()> open,
      std::function<void()> showBrowser,
      bool initiallyBypassed = false);
  void resized() override;
  void paint(juce::Graphics& graphics) override;

private:
  PluginSlotKind kind_;
  juce::TextButton power_{"PWR"};
  juce::TextButton open_;
  juce::TextButton browser_{"v"};
};

class PluginEditorWindow final : public juce::DocumentWindow {
public:
  PluginEditorWindow(
      juce::AudioProcessor& processor,
      std::function<void(bool)> bypassChanged,
      juce::StringArray sidechainSources = {},
      std::function<void(const juce::String&)> sidechainChanged = {},
      bool initiallyBypassed = false);
  void closeButtonPressed() override;

private:
  class Content;
  std::unique_ptr<Content> content_;
};

} // namespace daw::native
