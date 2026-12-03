#include "NativeHostUI.h"

#include <algorithm>

namespace daw::native {
namespace {

constexpr auto background = juce::Colour(0xff1e1e1e);
constexpr auto panel = juce::Colour(0xff282828);
constexpr auto raised = juce::Colour(0xff323232);
constexpr auto border = juce::Colour(0xff121212);
constexpr auto text = juce::Colour(0xffe6e6e6);
constexpr auto muted = juce::Colour(0xff9a9a9a);

juce::String columnText(const ScanEntry& entry, int column) {
  const auto& description = entry.description;
  switch (column) {
    case 1: return description.name;
    case 2: return description.manufacturerName;
    case 3: return description.category;
    case 4: return description.pluginFormatName;
    case 5: return entry.validated ? "Validated" : entry.validationMessage;
    case 6: return description.version;
    case 7: return "Add";
    default: return {};
  }
}

class GenericControls final : public juce::Component {
public:
  explicit GenericControls(juce::AudioProcessor& processor) {
    for (int index = 0; index < processor.getParameters().size(); ++index) {
      auto* parameter = processor.getParameters()[index];
      if (parameter == nullptr) continue;

      auto* label = labels_.add(new juce::Label({}, parameter->getName(64)));
      label->setColour(juce::Label::textColourId, text);
      addAndMakeVisible(label);

      auto* slider = sliders_.add(new juce::Slider());
      slider->setSliderStyle(juce::Slider::LinearHorizontal);
      slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
      slider->setRange(0.0, 1.0, 0.001);
      slider->setValue(parameter->getValue(), juce::dontSendNotification);
      slider->setColour(juce::Slider::thumbColourId, juce::Colour(0xff0a84ff));
      slider->onValueChange = [parameter, slider] {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(static_cast<float>(slider->getValue()));
        parameter->endChangeGesture();
      };
      addAndMakeVisible(slider);
    }
  }

  void resized() override {
    int y = 8;
    for (int i = 0; i < sliders_.size(); ++i) {
      labels_[i]->setBounds(8, y, 150, 26);
      sliders_[i]->setBounds(164, y, getWidth() - 172, 26);
      y += 34;
    }
  }

  void paint(juce::Graphics& graphics) override {
    graphics.fillAll(background);
  }

private:
  juce::OwnedArray<juce::Label> labels_;
  juce::OwnedArray<juce::Slider> sliders_;
};

} // namespace

DarkHostLookAndFeel::DarkHostLookAndFeel() {
  setColour(juce::ResizableWindow::backgroundColourId, background);
  setColour(juce::DocumentWindow::backgroundColourId, panel);
  setColour(juce::ListBox::backgroundColourId, panel);
  setColour(juce::TableListBox::backgroundColourId, panel);
  setColour(juce::TextEditor::backgroundColourId, raised);
  setColour(juce::TextEditor::textColourId, text);
  setColour(juce::TextButton::buttonColourId, raised);
  setColour(juce::TextButton::textColourOffId, text);
  setColour(juce::Label::textColourId, text);
}

PluginManagerComponent::PluginManagerComponent() {
  title_.setText("Plug-in Manager", juce::dontSendNotification);
  title_.setFont(juce::Font(20.0f, juce::Font::bold));
  title_.setColour(juce::Label::textColourId, text);
  addAndMakeVisible(title_);

  search_.setTextToShowWhenEmpty("Search name, manufacturer, or format", muted);
  search_.onTextChange = [this] { rebuildVisibleRows(); };
  addAndMakeVisible(search_);

  scanButton_.onClick = [this] {
    if (scanCallback_) scanCallback_();
  };
  addAndMakeVisible(scanButton_);

  table_.getHeader().addColumn("Name", 1, 220, 130, 360);
  table_.getHeader().addColumn("Manufacturer", 2, 150, 100, 240);
  table_.getHeader().addColumn("Category", 3, 120, 80, 200);
  table_.getHeader().addColumn("Format", 4, 80, 70, 120);
  table_.getHeader().addColumn("Compatibility", 5, 230, 160, 360);
  table_.getHeader().addColumn("Version", 6, 100, 70, 160);
  table_.getHeader().addColumn("Add", 7, 55, 45, 70);
  table_.setColour(juce::ListBox::backgroundColourId, panel);
  table_.setColour(juce::ListBox::outlineColourId, border);
  table_.setOutlineThickness(1);
  addAndMakeVisible(table_);
}

void PluginManagerComponent::setEntries(std::vector<ScanEntry> entries) {
  entries_ = std::move(entries);
  rebuildVisibleRows();
}

void PluginManagerComponent::setScanning(bool scanning) {
  scanButton_.setEnabled(!scanning);
  table_.setEnabled(!scanning);
}

void PluginManagerComponent::setScanCallback(std::function<void()> callback) {
  scanCallback_ = std::move(callback);
}

void PluginManagerComponent::setAddPluginCallback(AddPlugin callback) {
  addPlugin_ = std::move(callback);
}

void PluginManagerComponent::resized() {
  auto area = getLocalBounds().reduced(18);
  auto header = area.removeFromTop(38);
  title_.setBounds(header.removeFromLeft(260));
  scanButton_.setBounds(header.removeFromRight(126).reduced(2));
  search_.setBounds(header.reduced(2));
  area.removeFromTop(12);
  table_.setBounds(area);
}

void PluginManagerComponent::paint(juce::Graphics& graphics) {
  graphics.fillAll(background);
  graphics.setColour(border);
  graphics.drawRect(getLocalBounds(), 1);
}

int PluginManagerComponent::getNumRows() {
  return static_cast<int>(visibleRows_.size());
}

void PluginManagerComponent::paintRowBackground(
    juce::Graphics& graphics,
    int rowNumber,
    int width,
    int height,
    bool rowIsSelected) {
  auto colour = rowIsSelected ? juce::Colour(0xff383838) : panel;
  if ((rowNumber & 1) != 0 && !rowIsSelected) colour = colour.brighter(0.025f);
  graphics.setColour(colour);
  graphics.fillRect(0, 0, width, height);
  graphics.setColour(border);
  graphics.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
}

void PluginManagerComponent::paintCell(
    juce::Graphics& graphics,
    int rowNumber,
    int columnId,
    int width,
    int height,
    bool) {
  if (rowNumber < 0 || rowNumber >= static_cast<int>(visibleRows_.size())) return;
  const auto sourceIndex = visibleRows_[static_cast<size_t>(rowNumber)];
  if (sourceIndex >= entries_.size()) return;

  auto value = columnText(entries_[sourceIndex], columnId);
  graphics.setColour(columnId == 5 && !entries_[sourceIndex].validated
                         ? juce::Colour(0xffffc266)
                         : (columnId == 7 ? juce::Colour(0xff34c759) : text));
  graphics.setFont(13.0f);
  graphics.drawText(value, 6, 0, width - 12, height, juce::Justification::centredLeft, true);
}

void PluginManagerComponent::cellClicked(
    int rowNumber,
    int columnId,
    const juce::MouseEvent&) {
  if (columnId != 7 || rowNumber < 0 ||
      rowNumber >= static_cast<int>(visibleRows_.size())) return;

  const auto sourceIndex = visibleRows_[static_cast<size_t>(rowNumber)];
  if (addPlugin_) addPlugin_(entries_[sourceIndex].description);
}

void PluginManagerComponent::rebuildVisibleRows() {
  visibleRows_.clear();
  const auto query = search_.getText().trim().toLowerCase();
  for (size_t index = 0; index < entries_.size(); ++index) {
    const auto& description = entries_[index].description;
    const auto haystack = (description.name + " " + description.manufacturerName +
                           " " + description.pluginFormatName).toLowerCase();
    if (query.isEmpty() || haystack.contains(query)) visibleRows_.push_back(index);
  }
  table_.updateContent();
  table_.repaint();
}

PluginSlotComponent::PluginSlotComponent(
    juce::String name,
    PluginSlotKind kind,
    std::function<void(bool)> bypass,
    std::function<void()> open,
    std::function<void()> showBrowser,
    bool initiallyBypassed)
    : kind_(kind), open_(name) {
  power_.setClickingTogglesState(true);
  power_.setToggleState(!initiallyBypassed, juce::dontSendNotification);
  power_.onClick = [this, callback = std::move(bypass)] {
    if (callback) callback(!power_.getToggleState());
    repaint();
  };
  open_.onClick = std::move(open);
  browser_.onClick = std::move(showBrowser);
  addAndMakeVisible(power_);
  addAndMakeVisible(open_);
  addAndMakeVisible(browser_);
}

void PluginSlotComponent::resized() {
  auto area = getLocalBounds();
  power_.setBounds(area.removeFromLeft(30).reduced(2));
  browser_.setBounds(area.removeFromRight(28).reduced(2));
  open_.setBounds(area.reduced(2));
}

void PluginSlotComponent::paint(juce::Graphics& graphics) {
  const auto fill = !power_.getToggleState()
                        ? juce::Colour(0xff505050)
                        : kind_ == PluginSlotKind::midiEffect
                              ? juce::Colour(0xff28a745)
                              : kind_ == PluginSlotKind::instrument
                                    ? juce::Colour(0xff0a84ff)
                                    : juce::Colour(0xff1d6ce0);
  graphics.setColour(fill);
  graphics.fillRoundedRectangle(getLocalBounds().toFloat(), 5.0f);
  graphics.setColour(border);
  graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 5.0f, 1.0f);
}

class PluginEditorWindow::Content final : public juce::Component {
public:
  Content(
      juce::AudioProcessor& processor,
      std::function<void(bool)> bypassChanged,
      juce::StringArray sidechainSources,
      std::function<void(const juce::String&)> sidechainChanged,
      bool initiallyBypassed)
      : processor_(processor),
        bypassChanged_(std::move(bypassChanged)),
        sidechainChanged_(std::move(sidechainChanged)) {
    bypass_.setButtonText("Power");
    bypass_.setClickingTogglesState(true);
    bypass_.setToggleState(!initiallyBypassed, juce::dontSendNotification);
    bypass_.onClick = [this] {
      if (bypassChanged_) bypassChanged_(!bypass_.getToggleState());
    };
    addAndMakeVisible(bypass_);

    compare_.setButtonText("Compare A/B");
    compare_.onClick = [this] { compareState(); };
    addAndMakeVisible(compare_);

    mode_.addItem("Editor", 1);
    mode_.addItem("Controls", 2);
    mode_.setSelectedId(1, juce::dontSendNotification);
    mode_.onChange = [this] { updateMode(); };
    addAndMakeVisible(mode_);

    zoom_.addItem("75%", 75);
    zoom_.addItem("100%", 100);
    zoom_.addItem("125%", 125);
    zoom_.addItem("150%", 150);
    zoom_.addItem("200%", 200);
    zoom_.setSelectedId(100, juce::dontSendNotification);
    zoom_.onChange = [this] {
      if (editor_ != nullptr) {
        editor_->setScaleFactor(static_cast<float>(zoom_.getSelectedId()) / 100.0f);
        resized();
      }
    };
    addAndMakeVisible(zoom_);

    programs_.addItem("Preset", 1);
    for (int i = 0; i < processor_.getNumPrograms(); ++i) {
      programs_.addItem(processor_.getProgramName(i), i + 2);
    }
    programs_.onChange = [this] {
      const int item = programs_.getSelectedId();
      if (item > 1) processor_.setCurrentProgram(item - 2);
    };
    addAndMakeVisible(programs_);

    sidechain_.addItem("Sidechain: None", 1);
    for (int i = 0; i < sidechainSources.size(); ++i) {
      sidechain_.addItem(sidechainSources[i], i + 2);
    }
    sidechain_.onChange = [this, sidechainSources] {
      const auto item = sidechain_.getSelectedId() - 2;
      if (sidechainChanged_ && item >= 0 && item < sidechainSources.size()) {
        sidechainChanged_(sidechainSources[item]);
      }
    };
    addAndMakeVisible(sidechain_);

    editor_ = processor_.hasEditor() ? processor_.createEditorIfNeeded() : nullptr;
    if (editor_ != nullptr) {
      editorWidth_ = editor_->getWidth();
      editorHeight_ = editor_->getHeight();
      addAndMakeVisible(editor_);
    }
    controls_ = std::make_unique<GenericControls>(processor_);
    addAndMakeVisible(*controls_);
    controls_->setVisible(false);
  }

  void paint(juce::Graphics& graphics) override {
    graphics.fillAll(background);
  }

  void resized() override {
    auto area = getLocalBounds();
    auto header = area.removeFromTop(38).reduced(5, 2);
    bypass_.setBounds(header.removeFromLeft(66));
    header.removeFromLeft(4);
    compare_.setBounds(header.removeFromLeft(98));
    header.removeFromLeft(4);
    programs_.setBounds(header.removeFromLeft(200));
    header.removeFromLeft(4);
    sidechain_.setBounds(header.removeFromLeft(150));
    header.removeFromLeft(4);
    mode_.setBounds(header.removeFromLeft(100));
    header.removeFromLeft(4);
    zoom_.setBounds(header.removeFromLeft(78));
    if (editor_ != nullptr && mode_.getSelectedId() == 1) {
      const auto scale = static_cast<float>(zoom_.getSelectedId()) / 100.0f;
      editor_->setScaleFactor(scale);
      const auto width = static_cast<int>(editorWidth_ * scale);
      const auto height = static_cast<int>(editorHeight_ * scale);
      editor_->setBounds(area.withSizeKeepingCentre(width, height));
    } else {
      controls_->setBounds(area);
    }
  }

private:
  void updateMode() {
    const bool showEditor = mode_.getSelectedId() == 1 && editor_ != nullptr;
    if (editor_ != nullptr) editor_->setVisible(showEditor);
    controls_->setVisible(!showEditor);
    resized();
  }

  void compareState() {
    juce::MemoryBlock state;
    processor_.getStateInformation(state);
    if (compareState_.isEmpty()) {
      compareState_ = state;
    } else {
      processor_.setStateInformation(compareState_.getData(),
                                     static_cast<int>(compareState_.getSize()));
      compareState_ = state;
    }
  }

  juce::AudioProcessor& processor_;
  std::function<void(bool)> bypassChanged_;
  std::function<void(const juce::String&)> sidechainChanged_;
  juce::TextButton bypass_;
  juce::TextButton compare_;
  juce::ComboBox programs_;
  juce::ComboBox sidechain_;
  juce::ComboBox mode_;
  juce::ComboBox zoom_;
  juce::AudioProcessorEditor* editor_ = nullptr;
  int editorWidth_ = 0;
  int editorHeight_ = 0;
  std::unique_ptr<GenericControls> controls_;
  juce::MemoryBlock compareState_;
};

PluginEditorWindow::PluginEditorWindow(
    juce::AudioProcessor& processor,
    std::function<void(bool)> bypassChanged,
    juce::StringArray sidechainSources,
    std::function<void(const juce::String&)> sidechainChanged,
    bool initiallyBypassed)
    : juce::DocumentWindow(
          processor.getName(),
          panel,
          juce::DocumentWindow::closeButton),
      content_(std::make_unique<Content>(
          processor,
          std::move(bypassChanged),
          std::move(sidechainSources),
          std::move(sidechainChanged),
          initiallyBypassed)) {
  setUsingNativeTitleBar(true);
  setResizable(true, true);
  setContentOwned(content_.release(), true);
  centreWithSize(900, 650);
}

void PluginEditorWindow::closeButtonPressed() {
  setVisible(false);
}

} // namespace daw::native
