#include <algorithm>
#include <chrono>
#include <iostream>

#include "chrono/assets/ChVisualShapeTriangleMesh.h"
#include "chrono/geometry/ChTriangleMeshConnected.h"
#include "chrono_vehicle/ChVehicleDataPath.h"
#include "chrono_vehicle/wheeled_vehicle/ChWheeledVehicleVisualSystemVSG.h"

#include "core/scene.h"
#include "core/vehicle.h"
#include "peripherals/keyboard.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr double kStepSize = 5e-4;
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

    RigidTerrain terrain(vehicle.GetSystem());
    InitScene(terrain);

    constexpr double kStlScale = 1.0;
    auto mesh = ChTriangleMeshConnected::CreateFromSTLFile(GetVehicleDataFile("roxy/model/frame.STL"));
    ChMatrix33<> cadToChrono;
    cadToChrono << 0, 0, kStlScale,
                   kStlScale, 0, 0,
                   0, kStlScale, 0;
    mesh->Transform(ChVector3d(0, 0, 0), cadToChrono);

    auto frame = chrono_types::make_shared<ChVisualShapeTriangleMesh>();
    frame->SetMesh(mesh);
    frame->SetMutable(false);
    auto steel = chrono_types::make_shared<ChVisualMaterial>();
    steel->SetDiffuseColor(ChColor(0.55f, 0.56f, 0.58f));
    steel->SetMetallic(0.8f);
    steel->SetRoughness(0.4f);
    frame->AddMaterial(steel);
    vehicle.GetVehicle().GetChassisBody()->AddVisualShape(frame);
    auto bodyMesh = ChTriangleMeshConnected::CreateFromSTLFile(GetVehicleDataFile("roxy/model/panels.STL"));
    bodyMesh->Transform(ChVector3d(0, 0, 0), cadToChrono);

    auto body = chrono_types::make_shared<ChVisualShapeTriangleMesh>();
    body->SetMesh(bodyMesh);
    body->SetMutable(false);
    body->SetDoubleFaced(true);
    body->SetColor(ChColor(0.3f, 0.3f, 0.3f));
    vehicle.GetVehicle().GetChassisBody()->AddVisualShape(body);

    auto vis = chrono_types::make_shared<SimWindow>();
    vis->SetWindowTitle("sim");
    vis->SetWindowSize(1280, 720);
    vis->SetChaseCamera(ChVector3d(0, 0, 1.75), 6.0, 0.5);
    vis->AttachVehicle(&vehicle.GetVehicle());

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
    int tick = 0;

    while (vis->Run()) {
        const auto now = Clock::now();
        lag += std::min(std::chrono::duration<double>(now - last).count(), kMaxFrameTime);
        last = now;

        while (lag >= kStepSize) {
            const double time = vehicle.GetSystem()->GetChTime();
            keyboard->Advance(kStepSize);
            const DriverInputs inputs = keyboard->GetInputs();

            terrain.Synchronize(time);
            vehicle.Synchronize(time, inputs, terrain);
            vis->Synchronize(time, inputs);

            terrain.Advance(kStepSize);
            vehicle.Advance(kStepSize);
            vis->Advance(kStepSize);
            lag -= kStepSize;

            // Wheel centers in the chassis frame, 4x per second of sim time
            if (++tick % 250 == 0) {
                auto& v = vehicle.GetVehicle();
                auto chassis = v.GetChassisBody();
                std::cout << "t=" << time << " chassis z=" << chassis->GetPos().z()
                          << " speed=" << v.GetSpeed() << "\n";
                for (int axle = 0; axle < 2; axle++) {
                    for (auto side : {VehicleSide::LEFT, VehicleSide::RIGHT}) {
                        auto p = chassis->GetFrameRefToAbs().TransformPointParentToLocal(
                            v.GetWheel(axle, side)->GetPos());
                        std::cout << (axle == 0 ? "front " : "rear  ")
                                  << (side == VehicleSide::LEFT ? "L" : "R")
                                  << " x=" << p.x() << " y=" << p.y() << " z=" << p.z() << "\n";
                    }
                }
                for (auto side : {VehicleSide::LEFT, VehicleSide::RIGHT}) {
                    auto wheel = v.GetWheel(0, side);
                    ChVector3d axis = chassis->GetRot().RotateBack(wheel->GetState().rot.Rotate(ChVector3d(0, 1, 0)));
                    double toe_out_deg = (side == VehicleSide::LEFT ? std::atan2(-axis.x(), axis.y())
                                                                    : std::atan2(axis.x(), axis.y())) * CH_RAD_TO_DEG;
                    auto p = chassis->GetFrameRefToAbs().TransformPointParentToLocal(wheel->GetPos());
                    std::cout << "front " << (side == VehicleSide::LEFT ? "L" : "R")
                              << " toe_out_deg=" << toe_out_deg << " wheel_z=" << p.z() << "\n";
                }
                std::cout << "---\n";
            }
        }

        vis->BeginScene();
        vis->Render();
        vis->EndScene();
    }

    return 0;
}