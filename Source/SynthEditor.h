// Editeur de la version instrument : quatre onglets (SYNTH / ARP / EFFECTS / MATRIX) + clavier a l'ecran.
// L'onglet EFFECTS est l'editeur de Zephyr FX tel quel ; l'onglet SYNTH se pose par-dessus son corps (l'en-tete et les presets restent visibles).
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginEditor.h"

class LfoView : public juce::Component, private juce::Timer
{
public:
    // v7 : anime : l'onde defile comme sur un oscilloscope, a la vraie vitesse du LFO (60 images/s, seulement quand l'ecran est visible)
    LfoView (juce::AudioProcessorValueTreeState& a, const juce::String& waveId, const juce::String& slewId, const zephyr::Synth* s = nullptr, int index = 0)
        : apvts (a), wave (waveId), slew (slewId), synth (s), idx (index) { if (synth != nullptr) startTimerHz (60); }
    ~LfoView() override { stopTimer(); }
    void paint (juce::Graphics&) override;
private:
    void timerCallback() override;
    float value (const juce::String& id) const;
    float shapeAt (float ph, int w, float sl) const;
    juce::AudioProcessorValueTreeState& apvts;
    juce::String wave, slew;
    const zephyr::Synth* synth; int idx;
    // S&H : historique des vraies valeurs tirees (position en cycles du LFO, valeur), pour dessiner les marches reelles
    struct ShPt { double c; float v; };
    static constexpr int kHist = 512;
    ShPt hist[kHist] {}; int hHead = 0, hN = 0; double cyc = 0.0, lastMs = 0.0;
};


// Cadre d'ecran (lunette metal biseautee) autour d'un petit ecran ; renvoie la zone interieure
juce::Rectangle<float> drawBezel (juce::Graphics& g, juce::Rectangle<float> b);

// Vue animee : se redessine toute seule des qu'un des reglages lus change (courbes qui bougent avec les potards)
class LiveView : public juce::Component, protected juce::Timer
{
public:
    LiveView (juce::AudioProcessorValueTreeState& a, std::vector<juce::String> ids) : apvts (a), pids (std::move (ids)) { startTimerHz (20); }
    ~LiveView() override { stopTimer(); }
protected:
    float v (int i) const { auto* p = apvts.getRawParameterValue (pids[(size_t) i]); return p != nullptr ? p->load() : 0.f; }
    juce::AudioProcessorValueTreeState& apvts;
    std::vector<juce::String> pids;
private:
    virtual float extraHash() const { return 0.f; }                    // v10 : valeurs vivantes (filtre reel) qui doivent aussi faire redessiner
    void timerCallback() override { float h = extraHash(); for (size_t i = 0; i < pids.size(); ++i) h += v ((int) i) * (float) (i * 37 + 11); if (h != last) { last = h; repaint(); } }
    float last = -1.f;
};

// Reponse en frequence du filtre (modele choisi, coupure, resonance, passe-haut) : bouge avec les potards
class FilterView : public LiveView
{
public:
    const zephyr::Synth* syn = nullptr;                                 // v10 : si une note joue, la courbe suit le filtre reel
    void fastRefresh() { startTimerHz (30); }
    float extraHash() const override { return (syn != nullptr && syn->shownFltLive.load()) ? syn->shownFc.load() * 0.001f + syn->shownRes.load() * 3.f + syn->shownFh.load() * 0.0007f + syn->shownHRes.load() * 5.f + syn->shownMorph.load() * 7.f + 1.f : 0.f; }
    explicit FilterView (juce::AudioProcessorValueTreeState& a) : LiveView (a, { "s_ftype", "s_lpf", "s_lpfRes", "s_hpf", "s_hpfRes", "s_semMorph", "s_drive", "s_fltEnv", "s_key" }) {}
    void paint (juce::Graphics&) override;
};

// Courbe ADSR (filtre ou ampli) : bouge avec les potards. prefix : 'f' ou 'a'
class EnvView : public LiveView
{
public:
    EnvView (juce::AudioProcessorValueTreeState& a, char prefix)
        : LiveView (a, { juce::String ("s_") + prefix + "A", juce::String ("s_") + prefix + "D", juce::String ("s_") + prefix + "S", juce::String ("s_") + prefix + "R" }) {}
    void paint (juce::Graphics&) override;
};

// Flancs en bois, vis, aerations : decor de la fenetre (derriere l'editeur)
class WoodFrame : public juce::Component
{
public:
    static constexpr int kFlank = 26;
    WoodFrame() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
};

// Volet de la matrice de modulation : un menu deroulant au-dessus des deux onglets (SYNTH et EFFECTS)
class MatrixDrawer : public juce::Component
{
public:
    explicit MatrixDrawer (juce::AudioProcessorValueTreeState&);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    struct Row { juce::ComboBox src, dst, dir; DetentSlider amt { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox }; };      // dir : sens (avant / arriere / les deux)
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtt;
    std::vector<std::shared_ptr<void>> idAtt;       // attachements par identifiant (menus groupes)
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAtt;
};


// Etiquette de serigraphie (texte pose sur une plaque)
class Tag : public juce::Component
{
public:
    explicit Tag (const juce::String& t, juce::Justification j = juce::Justification::centredLeft, float h = 9.f) : text (t), just (j), size (h) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    juce::String text; juce::Justification just; float size;
};

// Grille de pas des notes : clic = silence / note / accent, rangee du bas = ratchet (1 a 4 repetitions)
class StepGrid : public juce::Component, private juce::Timer
{
public:
    explicit StepGrid (ZephyrAudioProcessor&);
    ~StepGrid() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void randomize();
    void clear();
    void setSpeedRow (bool s) { speedRow = s; repaint(); }       // rangee du bas : false = RATCHET, true = STEP SPEED (v4)
    // v7 : selection (clic sur les numeros, ou MAJ + clic), CTRL+D = dupliquer, CTRL+Z = annuler, CTRL+Y / CTRL+MAJ+Z = refaire, ECHAP = deselectionner
    bool keyPressed (const juce::KeyPress&) override;
    void pushUndo (int coalesce = -1);                          // a appeler AVANT chaque modification du motif (coalesce >= 0 : molette, une seule etape par geste)
    void duplicate();
    void undoRedo (bool redo);
private:
    int selA = -1, selB = -1; bool selecting = false;
    float mainBottom() const { return 16.f + ((float) getHeight() - 16.f) * 0.64f; }   // v7 : ligne des numeros (16 px) puis cases des notes, puis rangee du bas
    void timerCallback() override;
    void apply (const juce::MouseEvent&, bool first);
    bool speedRow = false;
    ZephyrAudioProcessor& proc;
    int shown = -2, paintState = 1, recSig = -1;
    bool ratchetRow = false;
};

// Piste de modulation : 16 barres reglables a la souris (clic droit = zero), longueur propre a chaque piste
class LaneEditor : public juce::Component, private juce::Timer
{
public:
    LaneEditor (ZephyrAudioProcessor&, int lane);
    ~LaneEditor() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    struct Kind { int type; int n; const juce::StringArray* names; juce::String baseId; };   // v10 : 0 continu, 1 tout-ou-rien, 2 choix a n crans
    Kind kind() const;
    bool keyPressed (const juce::KeyPress& k) override { return grid != nullptr && grid->keyPressed (k); }   // v7 : CTRL+Z / CTRL+D aussi depuis les pistes
    void randomize();
    void clear();
    StepGrid* grid = nullptr;
private:
    void timerCallback() override { const int c = proc.arpStepShown.load(); if (c != shown) { shown = c; repaint(); } }
    void apply (const juce::MouseEvent&);
    juce::Rectangle<float> cellRect (int k) const;
    int cellAt (float x) const;
    int dragCell = -1; float paintVal = 1.f;
    ZephyrAudioProcessor& proc;
    int lane, shown = -2;
};

class SynthPanel : public juce::Component, private juce::Timer
{
public:
    SynthPanel (ZephyrAudioProcessor&, int page);
    ~SynthPanel() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    void rebuild();                                 // changement de theme

private:
    void timerCallback() override;
    void mouseDown (const juce::MouseEvent&) override;
    std::vector<KnobUnit*> macroKnobs;
    KnobUnit* knob (juce::Component& parent, const char* id, const juce::String& text, const char* lo = "0", const char* hi = "10");
    ModuleUnit* unit (const juce::String& title);

    ZephyrAudioProcessor& proc;
    int page = 0;                                   // 0 : SYNTH, 1 : ARP
    std::vector<std::unique_ptr<ModuleUnit>> units;
    std::vector<std::unique_ptr<KnobUnit>> knobs;
    std::vector<std::unique_ptr<juce::Component>> owned;
    StepGrid* stepGrid = nullptr;                               // v7 : les pistes passent leurs CTRL+Z / CTRL+D a la grille
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtt;
    std::vector<LfoView*> lfoViews;
    std::vector<std::function<void()>> refreshers;   // v5 : reglages grises selon le mode (ARP / SEQ), libelles qui suivent l'etat
    std::vector<std::shared_ptr<void>> idAttachments;
    juce::Image tex;
    ModuleUnit* envLinkUnit = nullptr; ModuleUnit* envFltUnit = nullptr; juce::Component* envLinkView = nullptr; juce::ComboBox* envLinkDst = nullptr; KnobUnit* envLinkAmt = nullptr;   // LINK des enveloppes
};

// v10 : page MATRIX de la nouvelle interface : routes en lignes (quantite en barre bipolaire, apercu en direct), filtres par destination,
// sources de modulation en bas (LFO a editer) et les 8 macros
class MatrixPage : public juce::Component, private juce::Timer
{
public:
    explicit MatrixPage (ZephyrAudioProcessor&);
    ~MatrixPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void rebuild();                                 // changement de theme
    struct Row; struct Tile; struct Heads; struct RouteTags; struct BigCurve;
    void selectSource (int src);                    // tuile cliquee : LFO, ENV AMP, VELOCITY, AFTERTOUCH, WHEEL
    int selectedSrc() const { return selSrc; }
    ZephyrAudioProcessor& proc;
private:
    void timerCallback() override;
    void layoutRows();
    juce::String rowSignature() const;
    std::vector<std::unique_ptr<ModuleUnit>> units;                 // plaques : matrice, sources, LFO choisi, macros
    ModuleUnit *uMx = nullptr, *uSrc = nullptr, *uLfo = nullptr, *uMac = nullptr;
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<Heads> heads;
    std::unique_ptr<RouteTags> tags;
    juce::Component rowHolder;
    juce::Viewport rowView;
    juce::OwnedArray<juce::TextButton> chips;
    int filter = 0, used = 0, tick = 0;
    juce::String sig;
    std::vector<std::unique_ptr<Tile>> tiles;
    int selSrc = 0; bool shownLink = false;
    std::unique_ptr<BigCurve> bigCurve;
    std::unique_ptr<SegmentSelector> waveSel;
    std::vector<std::unique_ptr<juce::ComboBox>> edCombos;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> edComboAtt;
    std::unique_ptr<LedToggle> link;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> linkAtt;
    std::unique_ptr<LfoView> lfoView;
    std::vector<std::unique_ptr<KnobUnit>> lfoKnobs, macroKnobs;
    std::unique_ptr<juce::ComboBox> lfoSync;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> syncAtt;
    std::unique_ptr<LedToggle> retrig;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> retrigAtt;
    juce::Image tex;
};

// Fenetre redimensionnable : tout le contenu est dessine a la taille de conception puis mis a l'echelle.
class SynthEditor : public juce::AudioProcessorEditor
{
public:
    explicit SynthEditor (ZephyrAudioProcessor&);
    ~SynthEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showTab (int t);
    void configureMatrixBtn();                      // v10 : MATRIX = volet (ancienne interface) ou onglet (nouvelle)
    int curTab = 0;
    int designHeight() const;
    int designWidth() const;
    ZephyrLookAndFeel laf;
    ZephyrAudioProcessor& proc;
    juce::Component content;
    ZephyrEditor fx;
    std::unique_ptr<SynthPanel> synthPanel, arpPanel;
    std::unique_ptr<MatrixDrawer> matrix;
    std::unique_ptr<MatrixPage> matrixPage;
    std::unique_ptr<juce::Component> settingsPage;   // v10 : onglet SETTINGS
    WoodFrame wood;
    juce::TextButton synthTab { "SYNTH" }, arpTab { "ARP" }, fxTab { "EFFECTS" }, matrixBtn { "MATRIX" };
    juce::ComponentBoundsConstrainer constrainer;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthEditor)
};
