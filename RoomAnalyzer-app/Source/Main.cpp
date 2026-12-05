#include <juce_audio_utils/juce_audio_utils.h>
#include "MainComponent.h"

// the fixed-size panel, scaled to fit the window
class Root : public juce::Component
{
public:
    explicit Root (AppEngine& e) : panel (e) { addAndMakeVisible (panel); }
    void resized() override
    {
        const float s = juce::jmin ((float) getWidth() / MainComponent::W, (float) getHeight() / MainComponent::H);
        panel.setBounds (0, 0, MainComponent::W, MainComponent::H);
        panel.setTransform (juce::AffineTransform::scale (s).translated (((float) getWidth() - s * MainComponent::W) * 0.5f, ((float) getHeight() - s * MainComponent::H) * 0.5f));
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff050506)); }
private:
    MainComponent panel;
};

class RoomAnalyzerApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        engine = std::make_unique<AppEngine>();
        window = std::make_unique<Window> (getApplicationName(), *engine);
    }
    void shutdown() override { window.reset();  engine.reset(); }
    void systemRequestedQuit() override { quit(); }

private:
    class Window : public juce::DocumentWindow
    {
    public:
        Window (const juce::String& name, AppEngine& e) : DocumentWindow (name, juce::Colour (0xff101012), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new Root (e), true);
            setResizable (true, true);
            setResizeLimits (640, 420, 3200, 1900);
            centreWithSize (1280, 800);
            setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<AppEngine> engine;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (RoomAnalyzerApp)
