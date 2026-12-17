#pragma once

#include <string>

#include "chrono_vehicle/ChDriver.h"  // chrono::vehicle::DriverInputs

// Forward declarations so SDL stays out of this header.
struct _SDL_Joystick;
struct _SDL_Haptic;

// Axis/button numbers vary with driver and pedal mode. Set kWheelProbe = true in
// main.cpp, move each control, and put the indices you see here.
struct WheelConfig {
    int steerAxis = 0;
    int throttleAxis = 2;
    int brakeAxis = 1;
    int clutchAxis = -1;  // -1 = unused

    // Chrono: +steering = turn left. Wheel axis: + = turned right.
    bool invertSteering = true;
    double steerDeadzone = 0.005;  // fraction of full lock
    double pedalDeadzone = 0.03;   // fraction of travel

    // Pedal rest position in raw units: 0 = detect at startup (keep feet off),
    // +1 = released reads +32767, -1 = released reads -32768.
    int pedalRest = 0;

    int resetButton = -1;  // wheel button that does the same as R (-1 = none)
    int flipButton = -1;   // wheel button that does the same as F (-1 = none)
    bool logButtons = true;  // print "[wheel] button N pressed" to find the numbers

    // Force feedback: centering force computed here and sent as a constant force,
    // stiffer with speed, plus a damper. Force = spring * wheel travel (full lock = 1).
    bool forceFeedback = true;
    double ffbSpringMin = 0.6;  // at standstill
    double ffbSpringMax = 2.0;  // at ffbSpeedRef and above
    double ffbSpeedRef = 15.0;  // m/s
    double ffbMaxForce = 0.7;   // cap, 0..1 of motor strength
    double ffbDamper = 0.2;     // 0..1, 0 = off
    // 0 = find the force direction with a short pulse at startup (hands off the wheel).
    // If the wheel pushes away from center instead of back to it, set +1 or -1 here.
    int ffbSign = 0;
};

class WheelDriver {
  public:
    explicit WheelDriver(const WheelConfig& cfg = {});
    ~WheelDriver();
    WheelDriver(const WheelDriver&) = delete;
    WheelDriver& operator=(const WheelDriver&) = delete;

    // Call once per rendered frame. Reads the device and handles plug/unplug.
    void Poll();

    bool Connected() const { return m_js != nullptr; }
    chrono::vehicle::DriverInputs GetInputs() const;
    bool ConsumeReset();
    bool ConsumeFlip();

    // Call once per frame with vehicle speed (m/s).
    void UpdateForceFeedback(double speed);

    // Prints raw axes and pressed buttons on one line (for finding the mapping).
    void PrintRaw() const;

  private:
    void TryOpen();
    void Close();
    void OpenHaptic();
    void DetectFfbDirection();
    void Calibrate();
    double Pedal(int axis, double rest) const;

    WheelConfig m_cfg;
    bool m_sdlOk = false;
    bool m_hapticSubsystem = false;

    _SDL_Joystick* m_js = nullptr;
    int m_instanceId = -1;
    std::string m_name;

    bool m_calibrated = false;
    double m_throttleRest = 1.0;
    double m_brakeRest = 1.0;
    double m_clutchRest = 1.0;

    unsigned long long m_prevButtons = 0;
    bool m_resetPending = false;
    bool m_flipPending = false;

    _SDL_Haptic* m_haptic = nullptr;
    int m_constant = -1;
    int m_damper = -1;
    double m_ffbSign = 1.0;  // +1: a positive force level moves the axis positive
    double m_lastLevel = 0.0;
    unsigned m_lastFfbMs = 0;
};
