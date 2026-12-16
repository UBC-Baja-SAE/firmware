#include "core/vehicle.h"

#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "chrono_vehicle/ChPowertrainAssembly.h"
#include "chrono_vehicle/utils/ChUtilsJSON.h"


using namespace chrono;
using namespace chrono::vehicle;
namespace fs = std::filesystem;

constexpr double kSpawnHeight = -1.37;

constexpr const char* kVehicleJson      = "roxy.json";
constexpr const char* kEngineJson       = "powertrain/engine.json";
constexpr const char* kTransmissionJson = "powertrain/cvt.json";
constexpr const char* kTireJson         = "misc/tire.json";


static fs::path VehicleDir() {
    if (const char* env = std::getenv("VEHICLE_DIR")) return fs::path(env);
    return fs::path(SIM_ASSETS_DIR) / "roxy";
}

static std::string VehicleFile(const char* name) {
    const fs::path p = VehicleDir() / name;
    if (!fs::exists(p)) throw std::runtime_error("Missing vehicle file: " + p.string());
    return p.string();
}

void Vehicle::Initialize(double step_size) {
    m_vehicle = chrono_types::make_shared<WheeledVehicle>(VehicleFile(kVehicleJson), ChContactMethod::NSC);
    m_vehicle->Initialize(ChCoordsys<>(ChVector3d(0, 0, kSpawnHeight), QUNIT));
    m_vehicle->GetSystem()->SetCollisionSystemType(ChCollisionSystem::Type::BULLET);

    auto engine = ReadEngineJSON(VehicleFile(kEngineJson));
    auto transmission = ReadTransmissionJSON(VehicleFile(kTransmissionJson));
    m_vehicle->InitializePowertrain(chrono_types::make_shared<ChPowertrainAssembly>(engine, transmission));

    for (auto& axle : m_vehicle->GetAxles()) {
        for (auto& wheel : axle->GetWheels()) {
            auto tire = ReadTireJSON(VehicleFile(kTireJson));
            m_vehicle->InitializeTire(tire, wheel, VisualizationType::MESH);
        }
    }

    m_vehicle->SetChassisVisualizationType(VisualizationType::MESH);
    m_vehicle->SetSuspensionVisualizationType(VisualizationType::MESH);
    m_vehicle->SetSteeringVisualizationType(VisualizationType::MESH);
    m_vehicle->SetWheelVisualizationType(VisualizationType::MESH);

    (void)step_size;
}

void Vehicle::Synchronize(double time, const DriverInputs& inputs, RigidTerrain& terrain) {
    m_vehicle->Synchronize(time, inputs, terrain);
}

void Vehicle::Advance(double step) {
    m_vehicle->Advance(step);
}

void InitVehicle(Vehicle& vehicle, double step_size) {
    vehicle.Initialize(step_size);
}