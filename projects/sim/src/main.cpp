#include <algorithm>
#include <chrono>
#include <cmath>

#include "chrono/assets/ChVisualShapeTriangleMesh.h"
#include "chrono/geometry/ChTriangleMeshConnected.h"
#include "chrono_vehicle/ChVehicleDataPath.h"
#include "chrono_vehicle/wheeled_vehicle/ChWheeledVehicleVisualSystemVSG.h"

#include "core/scene.h"
#include "core/vehicle.h"
#include "peripherals/keyboard.h"
#include "core/paths.h"
#include "core/reset.h"
#include "peripherals/wheel.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr double kStepSize = 9e-4;
constexpr double kMaxFrameTime = 0.1;
constexpr bool kWheelProbe = false;  // true: print raw wheel axes/buttons to find the mapping

class SimWindow : public ChWheeledVehicleVisualSystemVSG {
  public:
    void Listen(vsg::ref_ptr<vsg::Visitor> handler) { m_viewer->addEventHandler(handler); }
};

int main() {
    // Packaged: data/ next to sim.exe. Dev: the source/install paths baked in by CMake.
    SetChronoDataPath(ResolveDataDir("chrono", SIM_CHRONO_DATA_DIR));
    SetVehicleDataPath(ResolveDataDir("assets", SIM_ASSETS_DIR));

    Vehicle vehicle;
    InitVehicle(vehicle, kStepSize);
    // Contact method (SMC) and solver (SparseLU) are set in core/vehicle.cpp.

    RigidTerrain terrain(vehicle.GetSystem());
    InitScene(terrain);

    auto vis = chrono_types::make_shared<SimWindow>();
    vis->SetWindowTitle("sim");
    vis->SetWindowSize(1280, 720);
    vis->SetChaseCamera(ChVector3d(0, 0, 1.75), 6.0, 0.5);
    vis->AttachVehicle(&vehicle.GetVehicle());
    //vehicle.GetVehicle().GetChassisBody()->SetFixed(true);

    vis->EnableSkyTexture(SkyMode::DOME);
    vis->SetCameraAngleDeg(75);
    vis->SetLightIntensity(1.0f);
    vis->SetLightDirection(1.5 * CH_PI_2, CH_PI_4);  // sun angle, height
    vis->EnableShadows();

    vis->Initialize();

    auto keyboard = KeyboardDriver::create();
    vis->Listen(keyboard);

    // Thrustmaster T150. Fill in axis/button indices after a run with kWheelProbe = true.
    WheelConfig wheelCfg;
    // wheelCfg.steerAxis = 0;
    // wheelCfg.throttleAxis = 2;
    // wheelCfg.brakeAxis = 1;
    // Press a wheel button and the console prints "[wheel] button N pressed": put N here.
    wheelCfg.resetButton = 8;  // same as R: back to spawn
    wheelCfg.flipButton = 9;   // same as F: level the car where it is
    WheelDriver wheel(wheelCfg);

    SystemSnapshot spawn;
    spawn.Capture(*vehicle.GetSystem());

    VehicleHome home;
    home.Capture(*vehicle.GetSystem(), vehicle.GetVehicle().GetChassisBody());

    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    auto lastProbe = last;
    double lag = 0;

    auto toeOut = [&](VehicleSide side) {
        auto& v = vehicle.GetVehicle();
        ChVector3d axis = v.GetChassisBody()->GetRot().RotateBack(
            v.GetWheel(0, side)->GetState().rot.Rotate(ChVector3d(0, 1, 0)));
        return (side == VehicleSide::LEFT ? std::atan2(-axis.x(), axis.y())
                                          : std::atan2(axis.x(), axis.y())) * CH_RAD_TO_DEG;
    };

    while (vis->Run()) {
        wheel.Poll();

        // Manual reset (R on keyboard, or the mapped wheel button)
        bool reset = keyboard->ConsumeReset();
        reset |= wheel.ConsumeReset();
        if (reset) {
            spawn.Restore(*vehicle.GetSystem());
            keyboard->Reset();
            last = Clock::now();
            lag = 0;
        }

        // Flip upright in place (F on keyboard, or the mapped wheel button)
        bool flip = keyboard->ConsumeRight();
        flip |= wheel.ConsumeFlip();
        if (flip) {
            home.Place();
            keyboard->Reset();
            last = Clock::now();
            lag = 0;
        }

        const auto now = Clock::now();
        lag += std::min(std::chrono::duration<double>(now - last).count(), kMaxFrameTime);
        last = now;

        if (kWheelProbe && now - lastProbe > std::chrono::milliseconds(250)) {
            wheel.PrintRaw();
            lastProbe = now;
        }

        // Wheel is read once per frame; the same inputs are held across the sub-steps.
        const bool useWheel = wheel.Connected();
        const DriverInputs wheelInputs = wheel.GetInputs();

        while (lag >= kStepSize) {
            const double time = vehicle.GetSystem()->GetChTime();
            keyboard->Advance(kStepSize);
            DriverInputs inputs = useWheel ? wheelInputs : keyboard->GetInputs();
            const double speed = std::abs(vehicle.GetVehicle().GetSpeed());
            //inputs.m_steering *= 1.0 / (1.0 + (speed / 8.0) * (speed / 8.0));
            //inputs.m_steering = 0;

            terrain.Synchronize(time);
            vehicle.Synchronize(time, inputs, terrain);
            vis->Synchronize(time, inputs);

            terrain.Advance(kStepSize);
            vehicle.Advance(kStepSize);
            vis->Advance(kStepSize);
            lag -= kStepSize;
        }

        wheel.UpdateForceFeedback(vehicle.GetVehicle().GetSpeed());

        vis->BeginScene();
        vis->Render();
        vis->EndScene();
    }

    return 0;
}