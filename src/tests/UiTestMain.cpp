#include "TestRuns.h"

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_MODAL_LOOPS_PERMITTED // 메시지를 돌리며 기다리는 시험이라 PC 에서만
 #include "../ui/MainComponent.h"
 #include "UiTest.h"

int pd::uiTestMain (const juce::File& pictures) { return runUiTest (pictures); }
#else
int pd::uiTestMain (const juce::File&) { return 1; }
#endif
