#include "peripherals/wheel.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

using chrono::vehicle::DriverInputs;

namespace {

double Clamp(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }

double ReadAxis(SDL_Joystick* js, int axis) {
    if (!js || axis < 0 || axis >= SDL_JoystickNumAxes(js))
        return 0.0;
    return Clamp(SDL_JoystickGetAxis(js, axis) / 32767.0, -1.0, 1.0);
}

double ApplyDeadzone(double v, double dz) {
    const double a = std::abs(v);
    if (a <= dz)
        return 0.0;
    return std::copysign((a - dz) / (1.0 - dz), v);
}

bool LooksLikeWheel(const char* name) {
    if (!name)
        return false;
    std::string s(name);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s.find("t150") != std::string::npos || s.find("thrustmaster") != std::string::npos ||
           s.find("wheel") != std::string::npos;
}

SDL_HapticEffect MakeConstant(double level) {
    SDL_HapticEffect e;
    SDL_memset(&e, 0, sizeof(e));
    e.type = SDL_HAPTIC_CONSTANT;
    e.constant.type = SDL_HAPTIC_CONSTANT;
    e.constant.direction.type = SDL_HAPTIC_CARTESIAN;
    e.constant.direction.dir[0] = 1;
    e.constant.length = SDL_HAPTIC_INFINITY;
    e.constant.level = (Sint16)(Clamp(level, -1.0, 1.0) * 0x7FFF);
    return e;
}

SDL_HapticEffect MakeCondition(Uint16 type, double strength) {
    SDL_HapticEffect e;
    SDL_memset(&e, 0, sizeof(e));
    e.type = type;
    e.condition.type = type;
    e.condition.length = SDL_HAPTIC_INFINITY;
    const Sint16 k = (Sint16)(Clamp(strength, 0.0, 1.0) * 0x7FFF);
    e.condition.right_sat[0] = 0xFFFF;
    e.condition.left_sat[0] = 0xFFFF;
    e.condition.right_coeff[0] = k;
    e.condition.left_coeff[0] = k;
    return e;
}

// Lets SDL read the device for a while without draining the event queue.
void PumpFor(Uint32 ms) {
    const Uint32 end = SDL_GetTicks() + ms;
    while (SDL_GetTicks() < end) {
        SDL_PumpEvents();
        SDL_Delay(5);
    }
}

std::string CapsString(unsigned int caps) {
    std::string s;
    auto add = [&](unsigned int bit, const char* name) {
        if (caps & bit) {
            s += ' ';
            s += name;
        }
    };
    add(SDL_HAPTIC_CONSTANT, "constant");
    add(SDL_HAPTIC_SINE, "sine");
    add(SDL_HAPTIC_SPRING, "spring");
    add(SDL_HAPTIC_DAMPER, "damper");
    add(SDL_HAPTIC_FRICTION, "friction");
    add(SDL_HAPTIC_GAIN, "gain");
    add(SDL_HAPTIC_AUTOCENTER, "autocenter");
    return s.empty() ? " none" : s;
}

}  // namespace

WheelDriver::WheelDriver(const WheelConfig& cfg) : m_cfg(cfg) {
    SDL_SetMainReady();

    // The Chrono/VSG window owns focus, so SDL must read the wheel in the background.
    SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    // Use the DirectInput path: that is the one SDL can open force feedback on.
    SDL_SetHint("SDL_JOYSTICK_RAWINPUT", "0");
    SDL_SetHint("SDL_JOYSTICK_WGI", "0");

    SDL_version v;
    SDL_GetVersion(&v);
    std::printf("[wheel] SDL %d.%d.%d\n", v.major, v.minor, v.patch);

    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) {
        std::fprintf(stderr, "[wheel] SDL joystick init failed: %s\n", SDL_GetError());
        return;
    }
    m_sdlOk = true;

    if (m_cfg.forceFeedback) {
        if (SDL_InitSubSystem(SDL_INIT_HAPTIC) == 0)
            m_hapticSubsystem = true;
        else
            std::fprintf(stderr, "[wheel] SDL haptic init failed: %s\n", SDL_GetError());
    }

    TryOpen();
    if (!m_js)
        std::printf("[wheel] no wheel found, using keyboard (plug it in any time)\n");
}

WheelDriver::~WheelDriver() {
    Close();
    if (m_hapticSubsystem)
        SDL_QuitSubSystem(SDL_INIT_HAPTIC);
    if (m_sdlOk)
        SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

void WheelDriver::TryOpen() {
    const int n = SDL_NumJoysticks();
    int pick = -1;
    for (int i = 0; i < n; ++i) {
        if (LooksLikeWheel(SDL_JoystickNameForIndex(i))) {
            pick = i;
            break;
        }
    }
    if (pick < 0 && n > 0)
        pick = 0;
    if (pick < 0)
        return;

    m_js = SDL_JoystickOpen(pick);
    if (!m_js) {
        std::fprintf(stderr, "[wheel] open failed: %s\n", SDL_GetError());
        return;
    }
    m_instanceId = SDL_JoystickInstanceID(m_js);
    const char* name = SDL_JoystickName(m_js);
    m_name = name ? name : "unknown";
    std::printf("[wheel] %s: %d axes, %d buttons\n", m_name.c_str(), SDL_JoystickNumAxes(m_js),
                SDL_JoystickNumButtons(m_js));

    m_calibrated = false;
    m_prevButtons = 0;
    m_resetPending = false;
    m_flipPending = false;
    OpenHaptic();
}

void WheelDriver::Close() {
    if (m_haptic) {
        SDL_HapticStopAll(m_haptic);
        SDL_HapticClose(m_haptic);
        m_haptic = nullptr;
    }
    m_constant = m_damper = -1;
    m_lastLevel = 0.0;
    if (m_js) {
        SDL_JoystickClose(m_js);
        m_js = nullptr;
        std::printf("[wheel] disconnected, using keyboard\n");
    }
    m_instanceId = -1;
}

void WheelDriver::OpenHaptic() {
    if (!m_cfg.forceFeedback || !m_js)
        return;
    if (!m_hapticSubsystem) {
        std::printf("[wheel] FFB off: SDL haptic subsystem did not start\n");
        return;
    }

    const int numHaptics = SDL_NumHaptics();
    std::printf("[wheel] %d force-feedback device(s) seen by SDL\n", numHaptics);
    for (int i = 0; i < numHaptics; ++i) {
        const char* hn = SDL_HapticName(i);
        std::printf("[wheel]   %d: %s\n", i, hn ? hn : "?");
    }

    // 1) The normal route: FFB on the same device we read the axes from.
    const int isHaptic = SDL_JoystickIsHaptic(m_js);
    if (isHaptic == 1) {
        m_haptic = SDL_HapticOpenFromJoystick(m_js);
        if (!m_haptic)
            std::printf("[wheel] SDL_HapticOpenFromJoystick failed: %s\n", SDL_GetError());
    } else {
        std::printf("[wheel] SDL reports no FFB on the joystick (%d) %s\n", isHaptic, SDL_GetError());
    }

    // 2) Fallback: open the FFB device by name.
    for (int i = 0; !m_haptic && i < numHaptics; ++i) {
        if (!LooksLikeWheel(SDL_HapticName(i)))
            continue;
        m_haptic = SDL_HapticOpen(i);
        if (m_haptic)
            std::printf("[wheel] opened FFB device %d by name\n", i);
        else
            std::printf("[wheel] SDL_HapticOpen(%d) failed: %s\n", i, SDL_GetError());
    }

    if (!m_haptic) {
        std::printf("[wheel] FFB off. Check the Thrustmaster driver is installed and that the force tests in\n"
                    "        the Thrustmaster Control Panel move the wheel.\n");
        return;
    }

    const unsigned int caps = SDL_HapticQuery(m_haptic);
    std::printf("[wheel] FFB axes: %d, effects:%s\n", SDL_HapticNumAxes(m_haptic), CapsString(caps).c_str());

    if (caps & SDL_HAPTIC_GAIN)
        SDL_HapticSetGain(m_haptic, 100);

    if (caps & SDL_HAPTIC_CONSTANT) {
        SDL_HapticEffect e = MakeConstant(0.0);
        m_constant = SDL_HapticNewEffect(m_haptic, &e);
        if (m_constant < 0 || SDL_HapticRunEffect(m_haptic, m_constant, 1) != 0) {
            std::printf("[wheel] constant force failed: %s\n", SDL_GetError());
            m_constant = -1;
        }
    } else {
        std::printf("[wheel] device has no constant-force effect\n");
    }

    if (m_constant < 0) {
        // Can't drive our own centering; at least let the wheel center itself.
        if (caps & SDL_HAPTIC_AUTOCENTER)
            SDL_HapticSetAutocenter(m_haptic, 50);
        return;
    }

    if (caps & SDL_HAPTIC_AUTOCENTER)
        SDL_HapticSetAutocenter(m_haptic, 0);  // our centering force replaces the device's own

    DetectFfbDirection();

    if ((caps & SDL_HAPTIC_DAMPER) && m_cfg.ffbDamper > 0) {
        SDL_HapticEffect e = MakeCondition(SDL_HAPTIC_DAMPER, m_cfg.ffbDamper);
        m_damper = SDL_HapticNewEffect(m_haptic, &e);
        if (m_damper < 0 || SDL_HapticRunEffect(m_haptic, m_damper, 1) != 0) {
            std::printf("[wheel] damper failed: %s\n", SDL_GetError());
            m_damper = -1;
        }
    }
    std::printf("[wheel] force feedback on (damper %s)\n", m_damper >= 0 ? "on" : "off");
}

void WheelDriver::DetectFfbDirection() {
    if (m_cfg.ffbSign != 0) {
        m_ffbSign = m_cfg.ffbSign > 0 ? 1.0 : -1.0;
        return;
    }

    PumpFor(50);
    const double x0 = ReadAxis(m_js, m_cfg.steerAxis);
    const double level = x0 > 0 ? -0.3 : 0.3;  // push toward the side with more room

    SDL_HapticEffect e = MakeConstant(level);
    SDL_HapticUpdateEffect(m_haptic, m_constant, &e);
    PumpFor(250);
    const double x1 = ReadAxis(m_js, m_cfg.steerAxis);
    e = MakeConstant(0.0);
    SDL_HapticUpdateEffect(m_haptic, m_constant, &e);

    const double dx = x1 - x0;
    if (std::abs(dx) > 0.005) {
        m_ffbSign = (dx * level > 0) ? 1.0 : -1.0;
        std::printf("[wheel] FFB test pulse: wheel moved %.1f%% of travel, sign %+.0f\n", 50.0 * std::abs(dx),
                    m_ffbSign);
    } else {
        m_ffbSign = 1.0;
        std::printf("[wheel] FFB test pulse: wheel did not move. Either your hands were on it, or forces\n"
                    "        aren't reaching the motor. If it pushes away from center, set ffbSign = -1.\n");
    }
}

void WheelDriver::Calibrate() {
    // Work out which raw extreme is "released" for each pedal, assuming feet are off.
    auto rest = [&](int axis) -> double {
        if (m_cfg.pedalRest != 0)
            return m_cfg.pedalRest > 0 ? 1.0 : -1.0;
        Sint16 init = 0;
        if (axis >= 0 && SDL_JoystickGetAxisInitialState(m_js, axis, &init) && std::abs((int)init) > 16000)
            return init > 0 ? 1.0 : -1.0;
        return 1.0;  // Thrustmaster default: released = +32767
    };
    m_throttleRest = rest(m_cfg.throttleAxis);
    m_brakeRest = rest(m_cfg.brakeAxis);
    m_clutchRest = rest(m_cfg.clutchAxis);
    m_calibrated = true;
}

void WheelDriver::Poll() {
    if (!m_sdlOk)
        return;

    // Pumping events also refreshes joystick state.
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_JOYDEVICEADDED && !m_js)
            TryOpen();
        else if (e.type == SDL_JOYDEVICEREMOVED && m_js && e.jdevice.which == m_instanceId)
            Close();
    }
    if (!m_js)
        return;

    if (!m_calibrated)
        Calibrate();

    // Latch button presses (edge, not level) for reset/flip, and log them.
    const int nb = std::min(SDL_JoystickNumButtons(m_js), 64);
    unsigned long long buttons = 0;
    for (int i = 0; i < nb; ++i)
        if (SDL_JoystickGetButton(m_js, i))
            buttons |= 1ull << i;
    const unsigned long long pressed = buttons & ~m_prevButtons;
    m_prevButtons = buttons;
    for (int i = 0; i < nb; ++i) {
        if (!(pressed & (1ull << i)))
            continue;
        if (i == m_cfg.resetButton)
            m_resetPending = true;
        if (i == m_cfg.flipButton)
            m_flipPending = true;
        if (m_cfg.logButtons)
            std::printf("[wheel] button %d pressed%s\n", i,
                        i == m_cfg.resetButton ? " (reset)" : i == m_cfg.flipButton ? " (flip)" : "");
    }
}

double WheelDriver::Pedal(int axis, double rest) const {
    if (axis < 0)
        return 0.0;
    const double v = ReadAxis(m_js, axis);
    const double p = 0.5 * (1.0 - rest * v);  // 0 released, 1 floored
    const double dz = m_cfg.pedalDeadzone;
    return Clamp((p - dz) / (1.0 - 2.0 * dz), 0.0, 1.0);  // deadzone at both ends
}

DriverInputs WheelDriver::GetInputs() const {
    DriverInputs in;
    in.m_steering = 0;
    in.m_throttle = 0;
    in.m_braking = 0;
    in.m_clutch = 0;
    if (!m_js)
        return in;

    double s = ApplyDeadzone(ReadAxis(m_js, m_cfg.steerAxis), m_cfg.steerDeadzone);
    in.m_steering = Clamp(m_cfg.invertSteering ? -s : s, -1.0, 1.0);
    in.m_throttle = Pedal(m_cfg.throttleAxis, m_throttleRest);
    in.m_braking = Pedal(m_cfg.brakeAxis, m_brakeRest);
    in.m_clutch = Pedal(m_cfg.clutchAxis, m_clutchRest);
    return in;
}

bool WheelDriver::ConsumeReset() {
    const bool r = m_resetPending;
    m_resetPending = false;
    return r;
}

bool WheelDriver::ConsumeFlip() {
    const bool r = m_flipPending;
    m_flipPending = false;
    return r;
}

void WheelDriver::UpdateForceFeedback(double speed) {
    if (!m_haptic || m_constant < 0 || !m_js)
        return;

    const double t = Clamp(std::abs(speed) / m_cfg.ffbSpeedRef, 0.0, 1.0);
    const double k = m_cfg.ffbSpringMin + t * (m_cfg.ffbSpringMax - m_cfg.ffbSpringMin);
    const double x = ReadAxis(m_js, m_cfg.steerAxis);
    const double level = Clamp(-m_ffbSign * k * x, -m_cfg.ffbMaxForce, m_cfg.ffbMaxForce);

    // Each DirectInput update is a blocking USB transfer, so send at most ~100 Hz
    // and skip changes too small to feel.
    const Uint32 now = SDL_GetTicks();
    if (now - m_lastFfbMs < 10 || std::abs(level - m_lastLevel) < 0.01)
        return;
    m_lastFfbMs = now;
    SDL_HapticEffect e = MakeConstant(level);
    if (SDL_HapticUpdateEffect(m_haptic, m_constant, &e) == 0)
        m_lastLevel = level;
}

void WheelDriver::PrintRaw() const {
    if (!m_js) {
        std::printf("[wheel] not connected\n");
        return;
    }
    std::printf("[wheel] axes:");
    for (int i = 0; i < SDL_JoystickNumAxes(m_js); ++i)
        std::printf(" %d:%6d", i, (int)SDL_JoystickGetAxis(m_js, i));
    std::printf("  buttons:");
    for (int i = 0; i < SDL_JoystickNumButtons(m_js); ++i)
        if (SDL_JoystickGetButton(m_js, i))
            std::printf(" %d", i);
    std::printf("\n");
}
