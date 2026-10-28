#pragma once

#include <algorithm>
#include <cmath>

// A bowed two-segment digital waveguide. Each ring stores the round trip from
// the bow contact to one fixed end and back. At the contact the incoming waves
// cross into the opposite segment; the stick-slip force is applied to both.
// The caller supplies the existing 65536-sample per-voice comb buffer, used
// only while LATEX is selected. No allocation or transcendental in Process.
namespace Latex {
constexpr int kSideSize = 32768;

struct State {
    int write = 0;
    float leftLoss = 0.0f;
    float rightLoss = 0.0f;
    float dc = 0.0f;
    float tension = -1.0f;
    float speed = -1.0f;
    float position = -1.0f;

    void Reset() { *this = State{}; }

    static float Read(const float* line, int write, float delay) {
        // A one-sample path is the upper pitch boundary. Linear interpolation
        // allows pitch and contact moves without changing ring length.
        const float read = float(write) - delay + float(kSideSize);
        const int i = int(read);
        const float frac = read - float(i);
        return line[i & (kSideSize - 1)] * (1.0f - frac)
             + line[(i + 1) & (kSideSize - 1)] * frac;
    }

    float Process(float* memory, float hz, float sampleRate, float grip, float tensionControl,
                  float surface, float bowSpeed, float contact, float push,
                  float bodyEnvelope, float bowEnvelope) {
        const float slew = std::min(1.0f, 240.0f / sampleRate);
        if (tension < 0.0f) {
            tension = tensionControl; speed = bowSpeed; position = contact;
        } else {
            tension += slew * (tensionControl - tension);
            speed += slew * (bowSpeed - speed);
            position += slew * (contact - position);
        }
        const float p = 0.20f + 0.60f * std::clamp(position, 0.0f, 1.0f);
        const float period = sampleRate / std::max(hz, 1.0f);
        const float dl = std::clamp(period * p, 1.0f, float(kSideSize - 2));
        const float dr = std::clamp(period * (1.0f - p), 1.0f, float(kSideSize - 2));
        const float inL = Read(memory, write, dl);
        const float inR = Read(memory + kSideSize, write, dr);

        // End reflections invert traveling velocity. SURFACE changes the
        // reflection bandwidth; TENSION changes mechanical loss. Both remain
        // strictly dissipative in the absence of the bow.
        const float brightness = std::clamp(surface, 0.0f, 1.0f);
        const float pole = std::min(0.98f, (0.08f + 0.84f * brightness) * 48000.0f / sampleRate);
        leftLoss += pole * (-inL - leftLoss);
        rightLoss += pole * (-inR - rightLoss);
        const float sustain = 0.89f + 0.106f * std::clamp(tension, 0.0f, 1.0f);
        const float fromL = leftLoss * sustain;
        const float fromR = rightLoss * sustain;

        const float bow = (0.02f + 0.78f * std::clamp(speed, 0.0f, 1.0f))
                        * std::clamp(push, 0.0f, 1.0f) * bowEnvelope;
        const float pressure = std::clamp(grip, 0.0f, 1.0f)
                             * std::clamp(push, 0.0f, 1.0f) * bowEnvelope;
        const float relative = bow - (fromL + fromR);
        const float absRel = std::fabs(relative);
        // Static friction is steep around zero relative velocity. Once it
        // slips, force falls toward dynamic friction; this negative-slope
        // region is what sustains chatter and rubbery squeaks in the loop.
        const float width = 0.08f + 0.20f * (1.0f - brightness);
        const float slip = absRel / width;
        const float force = pressure * relative
            * (2.4f / (1.0f + slip * slip) + 0.12f / (1.0f + absRel));
        const float outgoingL = std::clamp(fromR + force, -1.2f, 1.2f);
        const float outgoingR = std::clamp(fromL + force, -1.2f, 1.2f);
        memory[write] = outgoingL;
        memory[kSideSize + write] = outgoingR;
        write = (write + 1) & (kSideSize - 1);

        // A bridge pickup senses traveling velocity. A slow DC servo removes
        // static bow deflection without damping the waveguide itself.
        const float pickup = outgoingR - fromR;
        dc += std::min(1.0f, 31.4159f / sampleRate) * (pickup - dc);
        return (pickup - dc) * bodyEnvelope * 4.5f;
    }
};
} // namespace Latex
