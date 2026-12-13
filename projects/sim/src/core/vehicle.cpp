#include "core/vehicle.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr double kSpawnHeight = 0.5;

void InitVehicle(sedan::Sedan& sedan, double step_size) {
    sedan.SetContactMethod(ChContactMethod::NSC);
    sedan.SetInitPosition(ChCoordsys<>(ChVector3d(0, 0, kSpawnHeight), QUNIT));
    sedan.SetTireType(TireModelType::TMEASY);
    sedan.SetTireStepSize(step_size);
    sedan.Initialize();
    sedan.GetSystem()->SetCollisionSystemType(ChCollisionSystem::Type::BULLET);

    sedan.SetChassisVisualizationType(VisualizationType::MESH);
    sedan.SetSuspensionVisualizationType(VisualizationType::MESH);
    sedan.SetSteeringVisualizationType(VisualizationType::MESH);
    sedan.SetWheelVisualizationType(VisualizationType::MESH);
    sedan.SetTireVisualizationType(VisualizationType::MESH);
}