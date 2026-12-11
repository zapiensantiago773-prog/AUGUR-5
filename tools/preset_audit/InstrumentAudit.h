#pragma once

#include <juce_core/juce_core.h>

// --audit-instrument [report.txt]: AUGUR-5 checked through the real plugin, as a player hears it (D-070). Exit code =
// failures. See InstrumentAudit.cpp.
int instrumentAudit (const juce::File& report);
