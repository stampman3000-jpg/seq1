#pragma once
#include "Common.hpp"

// High-Level Full Screen Render Declarations
void DrawSequencerScreen(const UIState& state);
//void DrawTriggersScreen(const UIState& state);
void DrawSynthScreen(const UIState& state);
void DrawFilterLfoPage(const UIState& state);
void DrawGlobalFXPage(const UIState& state);
void DrawSystemMenu(const UIState& state);
void DrawModulationPopup(const UIState& state);
void DrawEnginePopup(const UIState& state);
// The engine modal's SOUND/FX tab and independent FX choice.
extern int enginePopupTab;
extern int fxPopupCursor;
void DrawPlaceholderPage(const UIState& state);
void DrawDiagnosticsScreen(const UIState& state);
void DrawSettingsHub(const UIState& state);

// Contextual LFO voice routing. IDs remain the persisted ModDestination values.
int BuildVoiceDestinations(const Track& target, int* out, int capacity);
bool VoiceDestinationAvailable(const Track& target, int destination);
const char* VoiceDestinationLabel(const Track& target, int destination);
