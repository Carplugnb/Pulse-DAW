#include "TestRuns.h"

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_MODAL_LOOPS_PERMITTED
 #include "PaintBench.h"
 #include "PerfBench.h"

int pd::benchMain (bool painting) { return painting ? runPaintBench() : runPerfBench(); }
#else
int pd::benchMain (bool) { return 1; }
#endif
