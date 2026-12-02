// quick smoke test while developing: every effect type with default values must produce finite output
#include <cstdio>
#include "../Source/dsp/MoneCore.h"
using namespace mone;
int main()
{
    const double sr = 48000;
    for (int fx = 1; fx < NumFx; ++fx)
    {
        Slot s; s.prepare (sr, 256);
        EngineState st; st.setDefaults (fx);
        s.set (st, Tempo{});
        std::vector<Real> iL (48000), iR (48000), oL (48000), oR (48000);
        uint32_t seed = 1;
        for (int i = 0; i < 48000; ++i) { iL[i] = (Real) ((detail::rand01 (seed) * 2 - 1) * 0.3); iR[i] = (Real) ((detail::rand01 (seed) * 2 - 1) * 0.3); }
        for (int p = 0; p < 48000; p += 256) { const int n = std::min (256, 48000 - p); s.process (&iL[p], &iR[p], &oL[p], &oR[p], n); }
        double e = 0, pk = 0; bool ok = true;
        for (int i = 0; i < 48000; ++i) { if (! std::isfinite (oL[i]) || ! std::isfinite (oR[i])) ok = false; e += oL[i] * oL[i]; pk = std::max (pk, std::fabs ((double) oL[i])); }
        std::printf ("%-18s rms %.3f peak %.3f %s\n", fxInfo (fx).name, std::sqrt (e / 48000), pk, ok ? "" : "NON-FINITE");
    }
}
