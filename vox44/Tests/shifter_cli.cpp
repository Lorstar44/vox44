// Offline harness: shifter_cli in.f32 out.f32 sampleRate pitchSt formantSt
#include "../Source/FormantPitchShifter.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
int main (int argc, char** argv)
{
    if (argc < 6) return 1;
    FILE* f = std::fopen (argv[1], "rb");
    std::fseek (f, 0, SEEK_END); long bytes = std::ftell (f); std::fseek (f, 0, SEEK_SET);
    std::vector<float> in ((size_t) bytes / 4), out (in.size());
    if (std::fread (in.data(), 4, in.size(), f) != in.size()) return 2;
    std::fclose (f);
    vox::FormantPitchShifter s;
    s.prepare (std::atof (argv[3]));
    s.setShift ((float) std::atof (argv[4]), (float) std::atof (argv[5]));
    s.reset();
    auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i < in.size(); ++i) out[i] = s.process (in[i]);
    double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    std::fprintf (stderr, "latency=%d samples, %.1f ms CPU for %.2f s audio (%.2f%% of one core)\n",
                  s.getLatencySamples(), ms, in.size() / std::atof (argv[3]), 100.0 * ms / (1000.0 * in.size() / std::atof (argv[3])));
    f = std::fopen (argv[2], "wb"); std::fwrite (out.data(), 4, out.size(), f); std::fclose (f);
}
