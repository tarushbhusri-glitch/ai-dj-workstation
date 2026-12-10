#include "SettingsPanels.h"

#include "MidiController.h"

#include "aidj/control/MusicServices.h"
#include "aidj/control/UpdateCheck.h"

#include <thread>

namespace aidj::app
{

namespace
{
juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

const char* kWeightNames[] = { "Rhythm / tempo", "Structure", "Energy", "Harmonic (key)", "Vocals", "Genre / mood" };
} // namespace

//==============================================================================
AiWeightsPanel::AiWeightsPanel (AppServices& s) : services (s)
{
    styleValue (caption, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    caption.setText ("How much each factor counts when the AI judges whether two tracks mix well (the share of the "
                     "compatibility score). The default suits most dance music; raise Harmonic for melodic sets.",
                     juce::dontSendNotification);
    addAndMakeVisible (caption);
    for (const auto* name : kWeightNames)
    {
        auto* l = labels.add (new juce::Label());
        styleCaption (*l);
        l->setText (juce::String (name).toUpperCase(), juce::dontSendNotification);
        addAndMakeVisible (l);
        auto* sl = sliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight));
        sl->setRange (0.0, 40.0, 1.0);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
        sl->onDragEnd = [this] { apply(); };
        sl->onValueChange = [this, sl] {
            if (! sl->isMouseButtonDown())
                apply();
        };
        addAndMakeVisible (sl);
    }
    resetWeights.onClick = [this] {
        const brain::CompatibilityWeights d;
        const double v[] = { d.rhythm, d.structure, d.energy, d.harmonic, d.vocal, d.genreMood };
        for (int i = 0; i < sliders.size(); ++i)
            sliders[i]->setValue (v[i], juce::dontSendNotification);
        apply();
    };
    forget.setColour (juce::TextButton::buttonColourId, Colours::error.withAlpha (0.3f));
    forget.setTooltip ("Deletes likes, dislikes, skips and transition ratings. Sessions and your library are kept.");
    forget.onClick = [this] {
        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::WarningIcon)
                           .withTitle ("Forget what the AI learned?")
                           .withMessage ("This deletes your likes, dislikes, skips and transition ratings. The AI goes back to "
                                         "choosing from your ratings and the request only.")
                           .withButton ("Forget", 1)
                           .withButton ("Cancel", 0);
        juce::AlertWindow::showAsync (options, [this] (int result) {
            if (result != 1)
                return;
            services.db().deleteFeedback();
            services.autoDj().relearn();
            refresh();
            if (onMessage)
                onMessage ("The AI's learned preferences were deleted");
        });
    };
    styleValue (learning, Fonts::small(), Colours::ai);
    for (auto* c : { (juce::Component*) &resetWeights, (juce::Component*) &forget, (juce::Component*) &learning })
        addAndMakeVisible (c);
    refresh();
}

void AiWeightsPanel::refresh()
{
    const auto& w = services.autoDj().weights();
    const double v[] = { w.rhythm, w.structure, w.energy, w.harmonic, w.vocal, w.genreMood };
    for (int i = 0; i < sliders.size(); ++i)
        sliders[i]->setValue (v[i], juce::dontSendNotification);
    const auto model = control::learnPreferences (services.db(), control::loadCandidates (services.db()));
    learning.setText ("What the AI has learned: " + utf8 (model.describe()), juce::dontSendNotification);
}

void AiWeightsPanel::apply()
{
    brain::CompatibilityWeights w;
    w.rhythm = sliders[0]->getValue();
    w.structure = sliders[1]->getValue();
    w.energy = sliders[2]->getValue();
    w.harmonic = sliders[3]->getValue();
    w.vocal = sliders[4]->getValue();
    w.genreMood = sliders[5]->getValue();
    if (w.total() <= 0.0)
        w = {};
    services.setWeights (w);
}

void AiWeightsPanel::resized()
{
    auto area = getLocalBounds();
    caption.setBounds (area.removeFromTop (34));
    const int colW = (area.getWidth() - 24) / 3;
    for (int row = 0; row < 2; ++row)
    {
        auto r = area.removeFromTop (44);
        for (int col = 0; col < 3; ++col)
        {
            const int i = row * 3 + col;
            auto cell = r.removeFromLeft (colW);
            r.removeFromLeft (12);
            labels[i]->setBounds (cell.removeFromTop (16));
            sliders[i]->setBounds (cell.removeFromTop (24));
        }
    }
    area.removeFromTop (6);
    learning.setBounds (area.removeFromTop (22));
    auto buttons = area.removeFromTop (Spacing::controlHeight);
    resetWeights.setBounds (buttons.removeFromLeft (150));
    buttons.removeFromLeft (Spacing::gap);
    forget.setBounds (buttons.removeFromLeft (240));
}

//==============================================================================
MidiPanel::MidiPanel (AppServices& s) : services (s)
{
    styleValue (help, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    help.setText ("Turn on your controller below, select a function and press Learn (or double-click it), then press the "
                  "button or move the knob you want to use. Jog wheels become nudge controls.",
                  juce::dontSendNotification);
    styleCaption (inputsCaption);
    inputsCaption.setText ("MIDI INPUTS", juce::dontSendNotification);
    styleValue (noInputs, Fonts::small(), Colours::textFaint);
    noInputs.setText ("No MIDI controller found. Connect one and press Rescan devices.", juce::dontSendNotification);
    for (int d = 0; d < 2; ++d)
        for (int a = 0; a < static_cast<int> (control::MidiAction::count); ++a)
            if (control::info (static_cast<control::MidiAction> (a)).perDeck)
                rows.push_back ({ static_cast<control::MidiAction> (a), d });
    for (int a = 0; a < static_cast<int> (control::MidiAction::count); ++a)
        if (! control::info (static_cast<control::MidiAction> (a)).perDeck)
            rows.push_back ({ static_cast<control::MidiAction> (a), 0 });
    table.setModel (this);
    table.setRowHeight (24);
    table.setColour (juce::ListBox::backgroundColourId, Colours::background);
    learnButton.setColour (juce::TextButton::buttonColourId, Colours::ai.withAlpha (0.45f));
    learnButton.onClick = [this] {
        auto& midi = services.midi();
        if (midi.map().isLearning())
        {
            midi.cancelLearn();
            return;
        }
        const auto r = table.getSelectedRow();
        if (r >= 0 && r < static_cast<int> (rows.size()))
            midi.beginLearn (rows[static_cast<std::size_t> (r)].action, rows[static_cast<std::size_t> (r)].deck);
    };
    clearButton.onClick = [this] {
        const auto r = table.getSelectedRow();
        if (r >= 0 && r < static_cast<int> (rows.size()))
            services.midi().clear (rows[static_cast<std::size_t> (r)].action, rows[static_cast<std::size_t> (r)].deck);
    };
    clearAllButton.onClick = [this] { services.midi().clearAll(); };
    rescanButton.onClick = [this] { refresh(); };
    services.midi().onMappingChanged = [this] {
        table.repaint();
        updateButtons();
    };
    services.midi().onActivity = [this] (const juce::String& text) {
        if (onMessage)
            onMessage (text);
    };
    for (auto* c : { (juce::Component*) &help, (juce::Component*) &inputsCaption, (juce::Component*) &noInputs,
                     (juce::Component*) &table, (juce::Component*) &learnButton, (juce::Component*) &clearButton,
                     (juce::Component*) &clearAllButton, (juce::Component*) &rescanButton })
        addAndMakeVisible (c);
    refresh();
}

MidiPanel::~MidiPanel()
{
    services.midi().onMappingChanged = nullptr;
    services.midi().onActivity = nullptr;
    table.setModel (nullptr);
}

void MidiPanel::refresh()
{
    inputToggles.clear();
    inputIds.clear();
    for (const auto& in : services.midi().inputs())
    {
        auto* t = inputToggles.add (new juce::ToggleButton (in.name));
        t->setToggleState (in.enabled, juce::dontSendNotification);
        const auto id = in.identifier;
        t->onClick = [this, t, id] { services.midi().setInputEnabled (id, t->getToggleState()); };
        inputIds.add (id);
        addAndMakeVisible (t);
    }
    noInputs.setVisible (inputToggles.isEmpty());
    table.updateContent();
    updateButtons();
    resized();
}

int MidiPanel::getNumRows()
{
    return static_cast<int> (rows.size());
}

void MidiPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;
    const auto& r = rows[static_cast<std::size_t> (row)];
    const auto& inf = control::info (r.action);
    const auto learningThis = services.midi().map().learningTarget() == std::make_optional (std::make_pair (r.action, r.deck));
    g.fillAll (learningThis ? Colours::ai.withAlpha (0.3f) : selected ? Colours::accent.withAlpha (0.2f) : juce::Colours::transparentBlack);
    auto area = juce::Rectangle<int> (0, 0, w, h).reduced (8, 0);
    g.setFont (juce::Font (Fonts::small()));
    g.setColour (Colours::textMuted);
    g.drawText (inf.perDeck ? (r.deck == 0 ? "Deck A" : "Deck B") : "Global", area.removeFromLeft (64), juce::Justification::centredLeft);
    g.setColour (Colours::textPrimary);
    g.drawText (inf.label, area.removeFromLeft (220), juce::Justification::centredLeft);
    const auto* b = services.midi().map().find (r.action, r.deck);
    g.setColour (learningThis ? Colours::ai : b != nullptr ? Colours::accent : Colours::textFaint);
    g.drawText (learningThis ? juce::String ("Move a control now...") : b != nullptr ? utf8 (b->describe()) : juce::String ("not mapped"),
                area, juce::Justification::centredLeft);
}

void MidiPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    if (row >= 0 && row < static_cast<int> (rows.size()))
        services.midi().beginLearn (rows[static_cast<std::size_t> (row)].action, rows[static_cast<std::size_t> (row)].deck);
}

void MidiPanel::updateButtons()
{
    const auto r = table.getSelectedRow();
    const bool sel = r >= 0 && r < static_cast<int> (rows.size());
    const bool learning = services.midi().map().isLearning();
    learnButton.setButtonText (learning ? "Cancel learn" : "Learn");
    learnButton.setEnabled (sel || learning);
    clearButton.setEnabled (sel && services.midi().map().find (rows[static_cast<std::size_t> (r)].action,
                                                                rows[static_cast<std::size_t> (r)].deck) != nullptr);
    clearAllButton.setEnabled (! services.midi().map().all().empty());
}

void MidiPanel::resized()
{
    auto area = getLocalBounds();
    help.setBounds (area.removeFromTop (34));
    inputsCaption.setBounds (area.removeFromTop (18));
    auto inputs = area.removeFromTop (26);
    rescanButton.setBounds (inputs.removeFromRight (130));
    if (inputToggles.isEmpty())
        noInputs.setBounds (inputs);
    for (auto* t : inputToggles)
    {
        t->setBounds (inputs.removeFromLeft (juce::jmin (260, inputs.getWidth())));
        inputs.removeFromLeft (8);
    }
    area.removeFromTop (8);
    auto buttons = area.removeFromBottom (Spacing::controlHeight);
    area.removeFromBottom (Spacing::gap);
    table.setBounds (area);
    learnButton.setBounds (buttons.removeFromLeft (130));
    buttons.removeFromLeft (Spacing::gap);
    clearButton.setBounds (buttons.removeFromLeft (100));
    buttons.removeFromLeft (Spacing::gap);
    clearAllButton.setBounds (buttons.removeFromLeft (100));
}

//==============================================================================
ServicesPanel::ServicesPanel (AppServices& s) : services (s)
{
    styleValue (help, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    help.setText (juce::String ("Where your music can come from. ")
                      + (control::CredentialStore::available()
                             ? "Any future sign-in would be kept in Windows Credential Manager, never in the app's files."
                             : "Sign-ins are not supported on this system."),
                  juce::dontSendNotification);
    addAndMakeVisible (help);
}

void ServicesPanel::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().withTrimmedTop (30);
    for (const auto& svc : control::musicServices())
    {
        auto r = area.removeFromTop (64).reduced (0, 4);
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (r.toFloat(), Spacing::radius);
        r = r.reduced (12, 6);
        const bool ok = svc.status == control::MusicService::Status::available;
        auto top = r.removeFromTop (20);
        g.setColour (ok ? Colours::accent : Colours::textFaint);
        g.setFont (juce::Font (Fonts::label()));
        g.drawText (ok ? "AVAILABLE" : "NOT AVAILABLE", top.removeFromRight (120), juce::Justification::centredRight);
        g.setColour (Colours::textPrimary);
        g.setFont (juce::Font (Fonts::body()));
        g.drawText (utf8 (svc.name), top, juce::Justification::centredLeft, true);
        g.setColour (Colours::textMuted);
        g.setFont (juce::Font (Fonts::small()));
        g.drawFittedText (utf8 (svc.detail), r, juce::Justification::topLeft, 2);
    }
}

void ServicesPanel::resized()
{
    help.setBounds (getLocalBounds().removeFromTop (28));
}

//==============================================================================
UpdatesPanel::UpdatesPanel (AppServices& s) : services (s)
{
    feedUrl = utf8 (services.db().setting ("update.feedUrl", AIDJ_UPDATE_FEED_URL));
    styleValue (info, Fonts::small(), Colours::textMuted, juce::Justification::topLeft);
    const bool configured = control::isSafeHttpsUrl (feedUrl.toStdString());
    info.setText (juce::String ("You have version ") + JUCE_APPLICATION_VERSION_STRING + ". "
                      + (configured ? "The app only checks when you press the button; it never downloads or installs anything by "
                                      "itself."
                                    : "This build has no update feed, so it never contacts the internet. Get new versions from "
                                      "where you downloaded this one."),
                  juce::dontSendNotification);
    styleValue (result, Fonts::small(), Colours::accent);
    checkButton.setEnabled (configured);
    checkButton.onClick = [this] { check(); };
    openButton.setVisible (false);
    openButton.onClick = [this] {
        if (control::isSafeHttpsUrl (downloadUrl.toStdString()))
            juce::URL (downloadUrl).launchInDefaultBrowser();
    };
    for (auto* c : { (juce::Component*) &info, (juce::Component*) &result, (juce::Component*) &checkButton, (juce::Component*) &openButton })
        addAndMakeVisible (c);
}

UpdatesPanel::~UpdatesPanel() = default;

void UpdatesPanel::check()
{
    checkButton.setEnabled (false);
    result.setText ("Checking...", juce::dontSendNotification);
    const auto url = feedUrl;
    std::thread ([url, weak = std::weak_ptr<bool> (alive), this] {
        juce::String body;
        int status = 0;
        if (auto stream = juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                 .withConnectionTimeoutMs (8000)
                                                                 .withStatusCode (&status)
                                                                 .withNumRedirectsToFollow (3)))
            body = stream->readString();
        juce::MessageManager::callAsync ([weak, this, body, status] {
            if (weak.expired())
                return;
            checkButton.setEnabled (true);
            if (body.isEmpty() || status >= 400)
            {
                result.setText ("Could not reach the update server" + (status > 0 ? " (HTTP " + juce::String (status) + ")" : juce::String()),
                                juce::dontSendNotification);
                result.setColour (juce::Label::textColourId, Colours::warning);
                return;
            }
            const auto current = core::Version::parse (JUCE_APPLICATION_VERSION_STRING).value_or (core::Version {});
            const auto r = control::evaluateUpdateManifest (body.toStdString(), current);
            result.setText (utf8 (r.message) + (r.info.notes.empty() || r.kind != control::UpdateCheckResult::Kind::updateAvailable
                                                    ? juce::String()
                                                    : ": " + utf8 (r.info.notes)),
                            juce::dontSendNotification);
            result.setColour (juce::Label::textColourId,
                              r.kind == control::UpdateCheckResult::Kind::error ? Colours::warning : Colours::accent);
            downloadUrl = utf8 (r.info.url);
            openButton.setVisible (r.kind == control::UpdateCheckResult::Kind::updateAvailable);
        });
    }).detach();
}

void UpdatesPanel::resized()
{
    auto area = getLocalBounds();
    info.setBounds (area.removeFromTop (34));
    auto row = area.removeFromTop (Spacing::controlHeight);
    checkButton.setBounds (row.removeFromLeft (170));
    row.removeFromLeft (Spacing::gap);
    openButton.setBounds (row.removeFromLeft (180));
    area.removeFromTop (6);
    result.setBounds (area.removeFromTop (22));
}

} // namespace aidj::app
