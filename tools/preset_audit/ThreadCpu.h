#pragma once

namespace augur::tools
{
// CPU time (user + kernel, in seconds) used so far by the calling thread / by the whole process. Kept out of
// main.cpp so the platform headers never meet JUCE's.
double threadCpuSeconds();
double processCpuSeconds();
} // namespace augur::tools
