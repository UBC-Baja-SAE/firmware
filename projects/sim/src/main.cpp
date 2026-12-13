#include <algorithm>
#include <chrono>

#include "chrono_vehicle/ChVehicleDataPath.h"
#include "chrono_vehicle/wheeled_vehicle/ChWheeledVehicleVisualSystemVSG.h"

#include "core/scene.h"
#include "core/vehicle.h"
#include "peripherals/keyboard.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr double kStepSize = 1e-3;
constexpr double kMaxFrameTime = 0.1;

class SimWindow : public ChWheeledVehicleVisualSystemVSG {
  public:
    void Listen(vsg::ref_ptr<vsg::Visitor> handler) { m_viewer->addEventHandler(handler); }
};

int main() {
    SetChronoDataPath(SIM_CHRONO_DATA_DIR);
    SetVehicleDataPath(SIM_VEHICLE_DATA_DIR);

    sedan::Sedan sedan;
    InitVehicle(sedan, kStepSize);

    RigidTerrain terrain(sedan.GetSystem());
    InitScene(terrain);

    auto vis = chrono_types::make_shared<SimWindow>();
    vis->SetWindowTitle("sim");
    vis->SetWindowSize(1280, 720);
    vis->SetChaseCamera(ChVector3d(0, 0, 1.75), 6.0, 0.5);
    vis->AttachVehicle(&sedan.GetVehicle());

    vis->EnableSkyTexture(SkyMode::DOME);
    vis->SetCameraAngleDeg(50);
    vis->SetLightIntensity(1.0f);
    vis->SetLightDirection(1.5 * CH_PI_2, CH_PI_4);  // sun angle, height
    vis->EnableShadows();

    vis->Initialize();

    auto keyboard = KeyboardDriver::create();
    vis->Listen(keyboard);

    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    double lag = 0;

    while (vis->Run()) {
        const auto now = Clock::now();
        lag += std::min(std::chrono::duration<double>(now - last).count(), kMaxFrameTime);
        last = now;

        while (lag >= kStepSize) {
            const double time = sedan.GetSystem()->GetChTime();
            keyboard->Advance(kStepSize);
            const DriverInputs inputs = keyboard->GetInputs();

            terrain.Synchronize(time);
            sedan.Synchronize(time, inputs, terrain);
            vis->Synchronize(time, inputs);

            terrain.Advance(kStepSize);
            sedan.Advance(kStepSize);
            vis->Advance(kStepSize);
            lag -= kStepSize;
        }

        vis->BeginScene();
        vis->Render();
        vis->EndScene();
    }

    return 0;
}