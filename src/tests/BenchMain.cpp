#include "TestRuns.h"

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_MODAL_LOOPS_PERMITTED
 #include "DspBench.h"
 #include "PaintBench.h"
 #include "PerfBench.h"

int pd::benchMain (const juce::String& which) { return which == "paint" ? runPaintBench() : which == "dsp" ? runDspBench() : runPerfBench(); }
#else
int pd::benchMain (const juce::String&) { return 1; }
#endif
