#pragma once
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

// Force feedback through SDL_Haptic. Open() returns false (and everything else becomes a no-op)
// if the device doesn't expose haptics, e.g. the T150 in generic mode on macOS.
class WheelForce {
  public:
    struct Config {
        double gain = 0.35;         // overall strength 0..1. Start low.
        double alignGain = 1.0;     // pull toward center from lateral acceleration
        double centerGain = 0.25;   // speed-dependent centering spring
        double damperGain = 0.25;   // speed-dependent damping, 0..1
        double maxLatAccel = 15.0;  // m/s^2 that gives full aligning force (about 1.5 g)
        double slewPerSec = 6.0;    // max force change per second, as a fraction of full scale
        // Matches steerSign in the wheel config when a positive device force pushes toward
        // the positive raw axis. If the wheel pulls AWAY from center, flip this.
        double sign = -1.0;
    };

    struct State {
        double speed = 0;    // m/s
        double yawRate = 0;  // rad/s, positive = turning left (Chrono ISO frame)
        double steer = 0;    // steering input sent to the car, -1..1, positive = left
    };

    bool Open(SDL_Joystick* joy) { return Open(joy, Config{}); }

    bool Open(SDL_Joystick* joy, const Config& cfg) {
        m_cfg = cfg;
        if (!joy) return false;
        if (SDL_JoystickIsHaptic(joy) != 1) {
            std::printf("ffb: SDL reports no haptic support on this device (no force feedback)\n");
            return false;
        }
        m_haptic = SDL_HapticOpenFromJoystick(joy);
        if (!m_haptic) {
            std::printf("ffb: SDL_HapticOpenFromJoystick failed: %s\n", SDL_GetError());
            return false;
        }
        const unsigned caps = SDL_HapticQuery(m_haptic);
        std::printf("ffb: %d haptic axes, constant=%d damper=%d spring=%d sine=%d autocenter=%d\n",
                    SDL_HapticNumAxes(m_haptic), !!(caps & SDL_HAPTIC_CONSTANT), !!(caps & SDL_HAPTIC_DAMPER),
                    !!(caps & SDL_HAPTIC_SPRING), !!(caps & SDL_HAPTIC_SINE), !!(caps & SDL_HAPTIC_AUTOCENTER));
        if (caps & SDL_HAPTIC_AUTOCENTER) SDL_HapticSetAutocenter(m_haptic, 0);

        if (!(caps & SDL_HAPTIC_CONSTANT)) {
            std::printf("ffb: no constant-force effect, giving up\n");
            Close();
            return false;
        }

        SDL_memset(&m_constant, 0, sizeof m_constant);
        m_constant.type = SDL_HAPTIC_CONSTANT;
        m_constant.constant.direction.type = SDL_HAPTIC_CARTESIAN;
        m_constant.constant.direction.dir[0] = 1;
        m_constant.constant.length = SDL_HAPTIC_INFINITY;
        m_constant.constant.level = 0;
        m_constantId = SDL_HapticNewEffect(m_haptic, &m_constant);
        if (m_constantId < 0) {
            std::printf("ffb: could not create constant effect: %s\n", SDL_GetError());
            Close();
            return false;
        }
        SDL_HapticRunEffect(m_haptic, m_constantId, 1);

        if (caps & SDL_HAPTIC_DAMPER) {
            SDL_memset(&m_damper, 0, sizeof m_damper);
            m_damper.type = SDL_HAPTIC_DAMPER;
            m_damper.condition.direction.type = SDL_HAPTIC_CARTESIAN;
            m_damper.condition.direction.dir[0] = 1;
            m_damper.condition.length = SDL_HAPTIC_INFINITY;
            m_damper.condition.right_sat[0] = m_damper.condition.left_sat[0] = 0xFFFF;
            m_damperId = SDL_HapticNewEffect(m_haptic, &m_damper);
            if (m_damperId >= 0) SDL_HapticRunEffect(m_haptic, m_damperId, 1);
        }
        std::printf("ffb: force feedback active (gain %.2f)\n", m_cfg.gain);
        return true;
    }

    ~WheelForce() { Close(); }

    bool Active() const { return m_haptic != nullptr; }

    // Call once per rendered frame.
    void Update(const State& s, double dt) {
        if (!m_haptic) return;
        dt = std::clamp(dt, 0.0, 0.1);

        const double speedFactor = std::clamp(s.speed / 8.0, 0.0, 1.0);
        const double latAccel = s.speed * s.yawRate;
        double t = -m_cfg.alignGain * std::clamp(latAccel / m_cfg.maxLatAccel, -1.0, 1.0)
                   - m_cfg.centerGain * s.steer * speedFactor;
        t = std::clamp(t, -1.0, 1.0) * m_cfg.gain * m_cfg.sign;
        if (!std::isfinite(t)) t = 0;

        // Slew limit so the force can never jump.
        const double maxStep = m_cfg.slewPerSec * dt;
        m_out += std::clamp(t - m_out, -maxStep, maxStep);

        Write(m_out, std::clamp(m_cfg.damperGain * speedFactor * m_cfg.gain, 0.0, 1.0));
    }

    // Zero everything immediately (reset, flip, pause).
    void Zero() {
        m_out = 0;
        if (m_haptic) Write(0, 0);
    }

  private:
    void Write(double force, double damping) {
        const Sint16 level = Sint16(std::clamp(force, -1.0, 1.0) * 32767.0);
        if (std::abs(level - m_lastLevel) > 40) {
            m_constant.constant.level = level;
            SDL_HapticUpdateEffect(m_haptic, m_constantId, &m_constant);
            m_lastLevel = level;
        }
        if (m_damperId >= 0) {
            const Sint16 c = Sint16(std::clamp(damping, 0.0, 1.0) * 32767.0);
            if (std::abs(c - m_lastDamp) > 40) {
                m_damper.condition.right_coeff[0] = m_damper.condition.left_coeff[0] = c;
                SDL_HapticUpdateEffect(m_haptic, m_damperId, &m_damper);
                m_lastDamp = c;
            }
        }
    }

    void Close() {
        if (!m_haptic) return;
        SDL_HapticStopAll(m_haptic);
        SDL_HapticClose(m_haptic);
        m_haptic = nullptr;
    }

    Config m_cfg;
    SDL_Haptic* m_haptic = nullptr;
    SDL_HapticEffect m_constant{}, m_damper{};
    int m_constantId = -1, m_damperId = -1;
    double m_out = 0;
    Sint16 m_lastLevel = 0, m_lastDamp = 0;
};