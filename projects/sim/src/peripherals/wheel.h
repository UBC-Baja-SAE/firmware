#pragma once
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#ifdef WHEEL_HID
#include <hidapi.h>
#ifdef __APPLE__
#include <hidapi_darwin.h>
#endif
#endif

#include "chrono_vehicle/ChDriver.h"

// Raw HID report reader. In the T150's generic "Thrustmaster FFB Wheel" mode, SDL cannot
// decode the pedals, but the analog values are in the raw report (see Config::hid*Byte).
#ifdef WHEEL_HID
class HidReport {
  public:
    ~HidReport() {
        if (m_dev) hid_close(m_dev);
        if (m_init) hid_exit();
    }

    bool Open() {
        if (hid_init() != 0) return false;
        m_init = true;
#ifdef __APPLE__
        hid_darwin_set_open_exclusive(0);  // share the device with SDL instead of seizing it
#endif
        hid_device_info* devs = hid_enumerate(0x044f, 0xb65d);  // generic FFB wheel
        if (!devs) devs = hid_enumerate(0x044f, 0);             // any Thrustmaster device
        if (devs) m_dev = hid_open_path(devs->path);
        hid_free_enumeration(devs);
        if (!m_dev) {
            std::printf("hid: could not open the wheel (macOS: allow Input Monitoring for CLion/terminal)\n");
            return false;
        }
        hid_set_nonblocking(m_dev, 1);
        std::printf("hid: reading raw reports for analog pedals\n");
        return true;
    }

    void Poll() {
        if (!m_dev) return;
        uint8_t buf[256];
        for (int i = 0; i < 64; ++i) {  // drain; keep the newest report
            const int n = hid_read(m_dev, buf, sizeof buf);
            if (n <= 0) break;
            m_report.assign(buf, buf + n);
        }
    }

    size_t Size() const { return m_report.size(); }
    uint8_t At(size_t i) const { return i < m_report.size() ? m_report[i] : 0; }

  private:
    hid_device* m_dev = nullptr;
    bool m_init = false;
    std::vector<uint8_t> m_report;
};
#else
class HidReport {
  public:
    bool Open() { return false; }
    void Poll() {}
    size_t Size() const { return 0; }
    uint8_t At(size_t) const { return 0; }
};
#endif

// Thrustmaster T150 (or any SDL joystick) -> Chrono DriverInputs.
// Steering comes from an SDL axis. Each pedal comes from, in priority order:
//   1. a raw HID report byte (analog, macOS generic mode),
//   2. an SDL axis (auto-bound or fixed in Config; the normal case on Windows),
//   3. SDL buttons as a ramped digital pedal.
class WheelDriver {
  public:
    struct Config {
        // -1 = auto-bind by prompting; >= 0 = use this axis index directly.
        int steerAxis = -1, throttleAxis = -1, brakeAxis = -1;
        int resetButton = 0, flipButton = 1;

        double steerGain = 1.0;       // 1.0 = full wheel lock -> full rack travel
                                      // 1080.0 / 248.0 would match the real car 1:1
        double steerSign = -1.0;      // flip if steering is reversed
        double steerGap = 9800.0;     // raw jump either side of center (generic mode); 0 if none
        double steerFullRaw = 32767;  // raw value at full lock; grows if exceeded
        double deadzone = 0.005;
        double pedalDeadzone = 0.02;

        bool bindPedalAxes = true;  // false = skip the pedal prompts

        // Raw HID report byte holding each pedal (0..255, 255 = pressed). -1 = unused.
        int hidThrottleByte = -1;
        int hidBrakeByte = -1;

        // Fallback digital pedals, used only if neither HID nor an axis provides that pedal.
        std::vector<int> throttleButtons = {};
        std::vector<int> brakeButtons = {};
        int buttonHoldMs = 250;   // keep a button pedal "held" between flickers
        double buttonRise = 3.0;  // pedal value per second while held
        double buttonFall = 6.0;  // pedal value per second after release

        bool debug = false;
    };

    static std::shared_ptr<WheelDriver> create() { return create(Config{}); }

    static std::shared_ptr<WheelDriver> create(const Config& cfg) {
        auto w = std::shared_ptr<WheelDriver>(new WheelDriver(cfg));
        return w->m_joy ? w : nullptr;
    }

    ~WheelDriver() {
        if (m_joy) SDL_JoystickClose(m_joy);
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    }

    bool HasSteering() const { return m_steer >= 0; }
    SDL_Joystick* Joystick() const { return m_joy; }
    bool HasThrottle() const {
        return HidActive(m_cfg.hidThrottleByte) || m_thr.axis >= 0 || !m_cfg.throttleButtons.empty();
    }
    bool HasBrake() const {
        return HidActive(m_cfg.hidBrakeByte) || m_brk.axis >= 0 || !m_cfg.brakeButtons.empty();
    }

    // Call once per rendered frame, not per physics substep.
    void Poll() {
        SDL_JoystickUpdate();
        m_hid.Poll();
        if (!SDL_JoystickGetAttached(m_joy)) return;

        const int n = SDL_JoystickNumAxes(m_joy);

        // Let the device settle, then remember the resting position of every axis.
        if (m_settle > 0) {
            if (--m_settle == 0) {
                m_base.resize(n);
                for (int i = 0; i < n; ++i) m_base[i] = SDL_JoystickGetAxis(m_joy, i);
                m_ready = true;
                m_lastTick = SDL_GetTicks();
                Prompt();
            }
            return;
        }

        if (m_stage != Stage::Done) {
            Bind(n);
            PedalHint();
        }

        const Uint32 tick = SDL_GetTicks();
        const double dt = std::min(0.1, (tick - m_lastTick) / 1000.0);
        m_lastTick = tick;

        if (m_steer >= 0) UpdateSteering();

        if (HidActive(m_cfg.hidThrottleByte))
            m_inputs.m_throttle = HidPedal(m_cfg.hidThrottleByte);
        else if (m_thr.axis >= 0)
            m_inputs.m_throttle = ReadPedal(m_thr);
        else if (!m_cfg.throttleButtons.empty())
            m_inputs.m_throttle = ButtonPedal(m_cfg.throttleButtons, m_thrDown, m_inputs.m_throttle, tick, dt);

        if (HidActive(m_cfg.hidBrakeByte))
            m_inputs.m_braking = HidPedal(m_cfg.hidBrakeByte);
        else if (m_brk.axis >= 0)
            m_inputs.m_braking = ReadPedal(m_brk);
        else if (!m_cfg.brakeButtons.empty())
            m_inputs.m_braking = ButtonPedal(m_cfg.brakeButtons, m_brkDown, m_inputs.m_braking, tick, dt);

        m_reset |= Edge(m_cfg.resetButton, m_prevReset);
        m_flip |= Edge(m_cfg.flipButton, m_prevFlip);

        if (m_cfg.debug) DebugPrint(n);
    }

    chrono::vehicle::DriverInputs GetInputs() const { return m_inputs; }
    bool ConsumeReset() { return std::exchange(m_reset, false); }
    bool ConsumeRight() { return std::exchange(m_flip, false); }  // flip

  private:
    enum class Stage { Steer, Throttle, Brake, Done };

    struct PedalAxis {
        int axis = -1;
        int rest = 0;
        int dir = 0;  // +1 or -1: which way the value moves when pressed (0 = not learned yet)
        double range = 1000.0;
    };

    explicit WheelDriver(const Config& cfg) : m_cfg(cfg) {
        m_steerMax = std::max(1000.0, m_cfg.steerFullRaw - m_cfg.steerGap);
        if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) return;
        const int n = SDL_NumJoysticks();
        int pick = -1;
        for (int i = 0; i < n; ++i) {
            const char* name = SDL_JoystickNameForIndex(i);
            std::printf("joystick %d: %s\n", i, name ? name : "?");
            if (pick < 0 && name && (std::string(name).find("T150") != std::string::npos ||
                                     std::string(name).find("Thrustmaster") != std::string::npos))
                pick = i;
        }
        if (pick < 0 && n > 0) pick = 0;
        if (pick >= 0) m_joy = SDL_JoystickOpen(pick);
        if (m_joy) {
            std::printf("wheel: %s, %d axes, %d buttons\n", SDL_JoystickName(m_joy), SDL_JoystickNumAxes(m_joy),
                        SDL_JoystickNumButtons(m_joy));
            m_steer = m_cfg.steerAxis;
            m_thr.axis = m_cfg.throttleAxis;
            m_brk.axis = m_cfg.brakeAxis;
            if (m_cfg.hidThrottleByte >= 0 || m_cfg.hidBrakeByte >= 0) m_hid.Open();
            m_stage = Stage::Steer;
            Advance();  // skip stages that were configured explicitly
        }
    }

    bool HidActive(int idx) const { return idx >= 0 && size_t(idx) < m_hid.Size(); }

    double HidPedal(int idx) const {
        const double v = m_hid.At(size_t(idx)) / 255.0;
        return v < m_cfg.pedalDeadzone ? 0.0 : v;
    }

    // Move to the next stage that still needs an axis.
    void Advance() {
        while (true) {
            if (m_stage == Stage::Steer && m_steer >= 0) m_stage = Stage::Throttle;
            else if (m_stage == Stage::Throttle && (m_thr.axis >= 0 || !m_cfg.bindPedalAxes)) m_stage = Stage::Brake;
            else if (m_stage == Stage::Brake && (m_brk.axis >= 0 || !m_cfg.bindPedalAxes)) m_stage = Stage::Done;
            else break;
        }
        if (m_ready) Prompt();
    }

    void Prompt() {
        m_stageStart = SDL_GetTicks();
        m_hinted = false;
        switch (m_stage) {
            case Stage::Steer:    std::printf(">> Turn the wheel a quarter turn and back to center...\n"); break;
            case Stage::Throttle: std::printf(">> Press the THROTTLE pedal fully, then release...\n"); break;
            case Stage::Brake:    std::printf(">> Press the BRAKE pedal fully, then release...\n"); break;
            case Stage::Done:     std::printf(">> Wheel ready. Turn lock to lock once to calibrate steering.\n"); break;
        }
    }

    void PedalHint() {
        if (m_hinted || m_steer < 0) return;
        if (m_stage != Stage::Throttle && m_stage != Stage::Brake) return;
        if (SDL_GetTicks() - m_stageStart < 8000) return;
        m_hinted = true;
        std::printf("   No pedal axis is moving. Using HID bytes / pedal button lists / keyboard instead.\n");
    }

    bool IsBound(int i) const { return i == m_steer || i == m_thr.axis || i == m_brk.axis; }

    void Bind(int n) {
        int best = -1;
        int bestDev = 2000;
        for (int i = 0; i < n; ++i) {
            if (IsBound(i)) continue;
            const int dev = std::abs(int(SDL_JoystickGetAxis(m_joy, i)) - int(m_base[i]));
            if (dev > bestDev) { bestDev = dev; best = i; }
        }
        if (best < 0) return;

        if (m_stage == Stage::Steer) {
            m_steer = best;
            std::printf("   steering -> axis %d\n", best);
        } else {
            PedalAxis& p = (m_stage == Stage::Throttle) ? m_thr : m_brk;
            p.axis = best;
            p.rest = m_base[best];
            // Learn the press direction from the way it actually moved.
            p.dir = (SDL_JoystickGetAxis(m_joy, best) > p.rest) ? 1 : -1;
            p.range = std::max(1000.0, double(bestDev));
            std::printf("   %s -> axis %d (rest %d, %s when pressed)\n",
                        m_stage == Stage::Throttle ? "throttle" : "brake", best, p.rest,
                        p.dir > 0 ? "rises" : "falls");
        }
        m_stage = (m_stage == Stage::Steer) ? Stage::Throttle : (m_stage == Stage::Throttle) ? Stage::Brake : Stage::Done;
        Advance();
    }

    void UpdateSteering() {
        const double raw = SDL_JoystickGetAxis(m_joy, m_steer);
        // Remove the dead jump around center, keeping the sign.
        const double v = std::copysign(std::max(0.0, std::abs(raw) - m_cfg.steerGap), raw);
        m_steerMax = std::max(m_steerMax, std::abs(v));
        double s = m_cfg.steerSign * m_cfg.steerGain * (v / m_steerMax);
        if (std::abs(s) < m_cfg.deadzone) s = 0;
        m_inputs.m_steering = std::clamp(s, -1.0, 1.0);
    }

    // Travel is measured from the learned rest value; range grows to the largest press seen.
    double ReadPedal(PedalAxis& p) {
        const int v = SDL_JoystickGetAxis(m_joy, p.axis);
        if (p.dir == 0) {  // axis set explicitly in Config: assume it rests at the high end if positive
            p.rest = m_base[p.axis];
            p.dir = p.rest > 0 ? -1 : 1;
        }
        const double dev = double(v - p.rest) * p.dir;
        p.range = std::max({p.range, dev, 1000.0});
        const double out = std::clamp(dev / p.range, 0.0, 1.0);
        return out < m_cfg.pedalDeadzone ? 0.0 : out;
    }

    // Digital pedal: held if any button was down within buttonHoldMs (hides the flicker),
    // then ramped so it behaves like a pedal rather than a switch.
    double ButtonPedal(const std::vector<int>& buttons, Uint32& lastDown, double value, Uint32 tick, double dt) {
        for (int b : buttons)
            if (b < SDL_JoystickNumButtons(m_joy) && SDL_JoystickGetButton(m_joy, b)) lastDown = tick;
        const bool held = lastDown != 0 && (tick - lastDown) < Uint32(m_cfg.buttonHoldMs);
        value += (held ? m_cfg.buttonRise : -m_cfg.buttonFall) * dt;
        return std::clamp(value, 0.0, 1.0);
    }

    bool Edge(int button, bool& prev) {
        const bool now = SDL_JoystickGetButton(m_joy, button) != 0;
        const bool rising = now && !prev;
        prev = now;
        return rising;
    }

    // At most 4 lines per second, and only when something changed noticeably.
    void DebugPrint(int n) {
        const Uint32 t = SDL_GetTicks();
        if (t < m_nextPrint) return;

        bool changed = (int)m_lastAxes.size() != n;
        m_lastAxes.resize(n, 0);
        for (int i = 0; i < n; ++i)
            if (std::abs(SDL_JoystickGetAxis(m_joy, i) - m_lastAxes[i]) >= 500) changed = true;

        Uint32 btn = 0;
        for (int b = 0; b < SDL_JoystickNumButtons(m_joy) && b < 32; ++b)
            if (SDL_JoystickGetButton(m_joy, b)) btn |= (1u << b);
        if (btn != m_lastBtn) changed = true;

        const int pedalSig = int(m_inputs.m_throttle * 20) * 100 + int(m_inputs.m_braking * 20);
        if (pedalSig != m_lastPedalSig) changed = true;
        if (!changed) return;

        m_nextPrint = t + 250;
        for (int i = 0; i < n; ++i) {
            m_lastAxes[i] = SDL_JoystickGetAxis(m_joy, i);
            std::printf("a%d=%6d ", i, m_lastAxes[i]);
        }
        std::printf("| steer=%.2f thr=%.2f brk=%.2f | btn=0x%x\n", m_inputs.m_steering, m_inputs.m_throttle,
                    m_inputs.m_braking, btn);
        m_lastBtn = btn;
        m_lastPedalSig = pedalSig;
    }

    Config m_cfg;
    SDL_Joystick* m_joy = nullptr;
    HidReport m_hid;
    chrono::vehicle::DriverInputs m_inputs{};
    bool m_reset = false, m_flip = false, m_prevReset = false, m_prevFlip = false;

    Stage m_stage = Stage::Steer;
    bool m_ready = false;
    int m_settle = 30;  // frames to wait before sampling resting positions
    std::vector<Sint16> m_base;
    int m_steer = -1;
    PedalAxis m_thr, m_brk;
    double m_steerMax = 22967.0;

    Uint32 m_stageStart = 0;
    bool m_hinted = false;
    Uint32 m_nextPrint = 0;
    Uint32 m_lastTick = 0, m_thrDown = 0, m_brkDown = 0;
    std::vector<int> m_lastAxes;
    Uint32 m_lastBtn = 0;
    int m_lastPedalSig = 0;
};