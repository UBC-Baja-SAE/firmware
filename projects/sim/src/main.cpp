#include <algorithm>
#include <chrono>

#include "chrono_vehicle/ChVehicleDataPath.h"
#include "chrono_vehicle/wheeled_vehicle/ChWheeledVehicleVisualSystemVSG.h"

#include "core/scene.h"
#include "core/vehicle.h"
#include "peripherals/keyboard.h"
#include "peripherals/wheel.h"
#include "peripherals/wheel_force.h"
#include "core/reset.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr double kStepSize = 2.5e-4;
constexpr double kMaxFrameTime = 0.1;

class SimWindow : public ChWheeledVehicleVisualSystemVSG {
  public:
    void Listen(vsg::ref_ptr<vsg::Visitor> handler) { m_viewer->addEventHandler(handler); }
};

int main() {
    SetChronoDataPath(SIM_CHRONO_DATA_DIR);
    SetVehicleDataPath(SIM_ASSETS_DIR);

    Vehicle vehicle;
    InitVehicle(vehicle, kStepSize);
    auto sys = vehicle.GetSystem();

    RigidTerrain terrain(sys);
    InitScene(terrain);

    sys->GetCollisionSystem()->BindAll();

    auto vis = chrono_types::make_shared<SimWindow>();
    vis->SetWindowTitle("sim");
    vis->SetWindowSize(1280, 720);
    vis->SetChaseCamera(ChVector3d(0, 0, 1.75), 6.0, 0.5);
    vis->AttachVehicle(&vehicle.GetVehicle());
    vis->EnableSkyTexture(SkyMode::DOME);
    vis->SetCameraAngleDeg(75);
    vis->SetLightDirection(1.5 * CH_PI_2, CH_PI_4);
    vis->Initialize();

    auto keyboard = KeyboardDriver::create();
    vis->Listen(keyboard);

    // Thrustmaster T150 on macOS (generic "FFB Wheel" mode):
    //   steering = SDL axis 0, pedals = analog bytes in the raw HID report,
    //   with the pedal buttons as a fallback if the HID device can't be opened.
    // nullptr if no wheel is connected -> keyboard only.
    WheelDriver::Config wcfg;
    wcfg.steerAxis = 0;          // skips the steering prompt
    wcfg.bindPedalAxes = false;  // pedals don't appear as SDL axes in this mode
    wcfg.hidBrakeByte = 17;      // 0..255, from the hiddump capture
    wcfg.hidThrottleByte = 18;   // 0..255
    wcfg.throttleButtons = {7};  // fallback only: 0x80
    wcfg.brakeButtons = {6};     // fallback only: 0x40
    wcfg.debug = false;
    auto wheel = WheelDriver::create(wcfg);

    // Force feedback: prints what the wheel supports; stays inactive if SDL has no haptics for it.
    WheelForce force;
    if (wheel) {
        WheelForce::Config fcfg;
        fcfg.gain = 0.35;
        fcfg.sign = wcfg.steerSign;  // flip to -wcfg.steerSign if the wheel pulls away from center
        force.Open(wheel->Joystick(), fcfg);
    }

    SystemSnapshot spawn;  // for R (reset)
    spawn.Capture(*sys);

    VehicleHome home;  // for F (flip)
    home.Capture(*sys, vehicle.GetVehicle().GetChassisBody());

    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    double lag = 0;
    DriverInputs lastInputs{};

    while (vis->Run()) {
        if (wheel)
            wheel->Poll();  // once per frame

        const bool reset = keyboard->ConsumeReset() || (wheel && wheel->ConsumeReset());
        const bool flip = keyboard->ConsumeRight() || (wheel && wheel->ConsumeRight());
        if (reset)
            spawn.Restore(*sys);
        if (flip)
            home.Place();
        if (reset || flip) {
            keyboard->Reset();
            force.Zero();
            last = Clock::now();
            lag = 0;
        }

        const auto now = Clock::now();
        const double frameDt = std::min(std::chrono::duration<double>(now - last).count(), kMaxFrameTime);
        lag += frameDt;
        last = now;

        while (lag >= kStepSize) {
            const double time = sys->GetChTime();
            keyboard->Advance(kStepSize);

            // Keyboard by default; the wheel overrides whatever it can provide.
            DriverInputs inputs = keyboard->GetInputs();
            if (wheel) {
                const DriverInputs w = wheel->GetInputs();
                if (wheel->HasSteering()) inputs.m_steering = w.m_steering;
                if (wheel->HasThrottle()) inputs.m_throttle = w.m_throttle;
                if (wheel->HasBrake()) inputs.m_braking = w.m_braking;
            }
            lastInputs = inputs;

            terrain.Synchronize(time);
            vehicle.Synchronize(time, inputs, terrain);
            vis->Synchronize(time, inputs);

            terrain.Advance(kStepSize);
            vehicle.Advance(kStepSize);
            vis->Advance(kStepSize);
            lag -= kStepSize;
        }

        if (force.Active()) {
            WheelForce::State fs;
            fs.speed = vehicle.GetVehicle().GetSpeed();
            fs.yawRate = vehicle.GetVehicle().GetChassisBody()->GetAngVelLocal().z();
            fs.steer = lastInputs.m_steering;
            force.Update(fs, frameDt);
        }

        vis->BeginScene();
        vis->Render();
        vis->EndScene();
    }

    return 0;
}