#include "ComputerCard.h"
#include <cmath>

/// DivCom

uint32_t xorshift32() {
    static uint32_t state = 2463534242;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

int16_t noise12() {
    return (int16_t)((xorshift32() >> 20) - 2048);
}

// calculate n as 1..31 from knob value 0..4095
uint8_t calc_n(int32_t knob) {
  return (uint8_t)(1 + (knob * 30 / 4095));
}

int32_t exp4000_vals[170] = { 2048, 2056, 2064, 2073, 2081, 2090, 2098, 2107, 2115, 2124, 2133, 2141, 2150, 2159, 2168, 2177, 2186, 2194, 2203, 2212, 2221, 2231, 2240, 2249, 2258, 2267, 2276, 2286, 2295, 2304, 2314, 2323, 2333, 2342, 2352, 2362, 2371, 2381, 2391, 2400, 2410, 2420, 2430, 2440, 2450, 2460, 2470, 2480, 2490, 2500, 2511, 2521, 2531, 2541, 2552, 2562, 2573, 2583, 2594, 2604, 2615, 2626, 2636, 2647, 2658, 2669, 2680, 2691, 2702, 2713, 2724, 2735, 2746, 2757, 2769, 2780, 2791, 2803, 2814, 2826, 2837, 2849, 2860, 2872, 2884, 2896, 2907, 2919, 2931, 2943, 2955, 2967, 2979, 2992, 3004, 3016, 3028, 3041, 3053, 3066, 3078, 3091, 3103, 3116, 3129, 3142, 3154, 3167, 3180, 3193, 3206, 3219, 3233, 3246, 3259, 3272, 3286, 3299, 3313, 3326, 3340, 3353, 3367, 3381, 3395, 3409, 3422, 3436, 3450, 3465, 3479, 3493, 3507, 3522, 3536, 3550, 3565, 3579, 3594, 3609, 3624, 3638, 3653, 3668, 3683, 3698, 3713, 3728, 3744, 3759, 3774, 3790, 3805, 3821, 3836, 3852, 3868, 3884, 3899, 3915, 3931, 3947, 3964, 3980, 3996, 4012, 4029, 4045, 4062, 4078 };
// Takes integers 0-2047
// Returns exponential values over a ratio ~4000 = 2^12
// from 256 to a bit over 10^6
int32_t Exp4000(int32_t in)
{
	int32_t oct = in / 170; // 0 to 12 inclusive
	int32_t suboct = in % 170;
	if (oct - 3 > 0)
		return exp4000_vals[suboct] << (oct - 3);
	else
		return exp4000_vals[suboct] >> (3 - oct);
}

class DivCom : public ComputerCard {

  bool lastComp;
  uint8_t counter;
  uint8_t n;
  int8_t hysteresis;
  bool reset;
  bool flipFlop;

public:
  DivCom() : lastComp(false), counter(0), n(0), hysteresis(10), reset(false), flipFlop(false) {
  }
  virtual void ProcessSample() {

    // lastComp is true if sig > ref.
    // sig is AudioIn1, or noise if not connected.
    // ref is static offset (from knob X) + AudioIn2 * scale (from knob Y)
    int16_t sig;
    if (Connected(Audio1)) {
      sig = AudioIn1();
    } else {
      sig = noise12();
    }

    // offset and scale are limited to avoid dead-zones.
    int32_t offset = ((KnobVal(X) - 2048) * 190) / 256;
    int32_t scale = ((KnobVal(Y) - 2048) * 190) / 256;
    
    int16_t ref = offset;
    if (Connected(Audio2)) {
      ref += (((int32_t)AudioIn2() * scale) >> 11);
    }

    bool changed = false; // true if comparator changed
    if (!lastComp && sig > ref + hysteresis) {
      lastComp = true;
      changed = true;
    } else if (lastComp && sig < ref - hysteresis) {
      lastComp = false;
      changed = true;
    }

    // output comparator
    AudioOut1(lastComp ? 2047 : -2048);
    LedOn(0, lastComp);

    // n is 1..31, defined by main knob
    n = calc_n(KnobVal(Main));
    // ... and then scaled by CV1
    if (Connected(CV1)) {
      int32_t cvin = CVIn1();
      if (cvin < 0) { cvin = 0; }
      n = 1 + ((n * cvin) >> 11);
    }

    if (PulseIn2RisingEdge()) {
      // save reset for next comparator change
      reset = true;
    }

    // increment counter for each time comparator goes high
    bool increment = false;
    if (Connected(Pulse1)) {
      changed = PulseIn1FallingEdge() || PulseIn1RisingEdge();
      increment = PulseIn1RisingEdge();
    } if (changed && lastComp) {
      increment = true;
    }

    if (increment) {
      counter += 1;
      if (counter >= n) {
        reset = true;
      }
    }

    if (reset) {
      reset = false;
      // reset counter and set clock divider output high
      AudioOut2(2047);
      LedOn(1, true);

      counter = 0;

      // update flipFlop output (high/low for one full cycle)
      flipFlop = !flipFlop;
      PulseOut1(flipFlop);
      LedOn(4, flipFlop);
    } else if (changed) {
      AudioOut2(-2048);
      LedOn(1, false);  
      PulseOut2(lastComp);
      LedOn(5, lastComp);
    }
    
    // CV1 outputs whole tone steps for the counter. 
    // direction (up/down) depends on the switch, CVIn2 inverts the direction
    if ((SwitchVal() == Up) != (CVIn2() > 1024)) {
      LedOn(2, true);
      LedBrightness(3, counter<<7);
      CVOut1MIDINote(60 + counter*2); // whole tones, up from 0V
    } else {
      LedOn(2, false);
      LedBrightness(3, (n-counter)<<7);
      CVOut1MIDINote(60 + 2*n - counter*2); // whole tones down
    }

    // CV2 outputs whole tones steps depending on the
    // current n value (depending on main knob and CV1)
    CVOut2MIDINote(60 + 2*(n-1));

  }
};


int main() {
  DivCom dc;
  dc.EnableNormalisationProbe();
  dc.Run();
}
