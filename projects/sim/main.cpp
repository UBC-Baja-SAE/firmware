#include <string>

#include "chrono/core/ChDataPath.h"
#include "chrono/core/ChRealtimeStep.h"
#include "chrono_vehicle/ChVehicleDataPath.h"
#include "chrono_vehicle/driver/ChInteractiveDriver.h"
#include "chrono_vehicle/terrain/RigidTerrain.h"
#include "chrono_vehicle/wheeled_vehicle/ChWheeledVehicleVisualSystemIrrlicht.h"
#include "chrono_models/vehicle/sedan/Sedan.h"

using namespace chrono;
using namespace chrono::vehicle;
using namespace chrono::vehicle::sedan;

int main() {
    SetChronoDataPath(CHRONO_DATA_DIR);
    SetVehicleDataPath(std::string(CHRONO_DATA_DIR) + "vehicle/");

    const double step = 1e-3;

    // Vehicle: Z up, X forward
    Sedan sedan;
    sedan.SetContactMethod(ChContactMethod::SMC);
    sedan.SetChassisCollisionType(CollisionType::NONE);
    sedan.SetInitPosition(ChCoordsys<>(ChVector3d(0, 0, 1.0), QUNIT));
    sedan.SetTireType(TireModelType::TMEASY);
    sedan.SetTireStepSize(step);
    sedan.Initialize();

    sedan.SetChassisVisualizationType(VisualizationType::MESH);
    sedan.SetSuspensionVisualizationType(VisualizationType::PRIMITIVES);
    sedan.SetSteeringVisualizationType(VisualizationType::PRIMITIVES);
    sedan.SetWheelVisualizationType(VisualizationType::MESH);
    sedan.SetTireVisualizationType(VisualizationType::MESH);

    sedan.GetSystem()->SetCollisionSystemType(ChCollisionSystem::Type::BULLET);

    // Flat 200 m x 200 m ground
    RigidTerrain terrain(sedan.GetSystem());
    auto material = chrono_types::make_shared<ChContactMaterialSMC>();
    material->SetFriction(0.9f);
    material->SetRestitution(0.01f);
    material->SetYoungModulus(2e7f);
    auto patch = terrain.AddPatch(material, CSYSNORM, 200, 200);
    patch->SetTexture(GetVehicleDataFile("terrain/textures/tile4.jpg"), 200, 200);
    terrain.Initialize();

    // Window with a chase camera
    auto vis = chrono_types::make_shared<ChWheeledVehicleVisualSystemIrrlicht>();
    vis->SetWindowTitle("Sedan");
    vis->SetWindowSize(1280, 720);
    vis->SetChaseCamera(ChVector3d(0.0, 0.0, 1.5), 6.0, 0.5);
    vis->Initialize();
    vis->AddLogo();
    vis->AddSkyBox();
    vis->AddTypicalLights();
    vis->AttachVehicle(&sedan.GetVehicle());

    // Keyboard driver
    ChInteractiveDriver driver(sedan.GetVehicle());
    driver.SetSteeringDelta(0.04);
    driver.SetThrottleDelta(0.2);
    driver.SetBrakingDelta(0.3);
    driver.Initialize();
    vis->AttachDriver(&driver);

    // Render at 50 fps, simulate at 1 kHz
    const int render_every = 20;
    int frame = 0;
    ChRealtimeStepTimer timer;

    while (vis->Run()) {
        double time = sedan.GetSystem()->GetChTime();

        if (frame % render_every == 0) {
            vis->BeginScene();
            vis->Render();
            vis->EndScene();
        }

        DriverInputs inputs = driver.GetInputs();

        driver.Synchronize(time);
        terrain.Synchronize(time);
        sedan.Synchronize(time, inputs, terrain);
        vis->Synchronize(time, inputs);

        driver.Advance(step);
        terrain.Advance(step);
        sedan.Advance(step);
        vis->Advance(step);

        frame++;
        timer.Spin(step);
    }
}