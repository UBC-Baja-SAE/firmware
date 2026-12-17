#include "core/vehicle.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <thread>   // at the top

#include "chrono/assets/ChVisualShapeTriangleMesh.h"
#include "chrono/collision/ChCollisionShapeBox.h"
#include "chrono/geometry/ChTriangleMeshConnected.h"
#include "chrono/physics/ChContactMaterialSMC.h"
#include "chrono_vehicle/ChPowertrainAssembly.h"
#include "chrono_vehicle/utils/ChUtilsJSON.h"

#include "chrono/solver/ChDirectSolverLS.h"
#include "chrono_vehicle/ChVehicleDataPath.h"

using namespace chrono;
using namespace chrono::vehicle;
namespace fs = std::filesystem;

constexpr double kSpawnHeight = -1.37;

constexpr const char* kVehicleJson      = "roxy.json";
constexpr const char* kEngineJson       = "powertrain/engine.json";
constexpr const char* kTransmissionJson = "powertrain/cvt.json";
constexpr const char* kTireJson         = "misc/tire.json";
constexpr const char* kFrameMesh        = "model/frame.STL";
constexpr const char* kPanelMesh        = "model/panels.STL";

static fs::path VehicleDir() {
    if (const char* env = std::getenv("VEHICLE_DIR")) return fs::path(env);
    return fs::path(GetVehicleDataPath()) / "roxy";
}

static std::string VehicleFile(const char* name) {
    const fs::path p = VehicleDir() / name;
    if (!fs::exists(p)) throw std::runtime_error("Missing vehicle file: " + p.string());
    return p.string();
}

static std::shared_ptr<ChTriangleMeshConnected> LoadMesh(const char* name) {
    auto mesh = ChTriangleMeshConnected::CreateFromSTLFile(VehicleFile(name));
    ChMatrix33<> cadToChrono;
    cadToChrono << 0, 0, 1,
                   1, 0, 0,
                   0, 1, 0;
    mesh->Transform(ChVector3d(0, 0, 0), cadToChrono);
    return mesh;
}

static void AddVisual(std::shared_ptr<ChBody> body, std::shared_ptr<ChTriangleMeshConnected> mesh, float gray,
                      float metallic = 0.0f, float roughness = 0.5f) {
    auto material = chrono_types::make_shared<ChVisualMaterial>();
    material->SetDiffuseColor(ChColor(gray, gray, gray));
    material->SetMetallic(metallic);
    material->SetRoughness(roughness);

    auto shape = chrono_types::make_shared<ChVisualShapeTriangleMesh>();
    shape->SetMesh(mesh);
    shape->SetMutable(false);
    shape->SetDoubleFaced(true);
    shape->AddMaterial(material);
    body->AddVisualShape(shape);
}

// Add rough collision to frame
static void AddCollision(std::shared_ptr<ChBody> body, const ChTriangleMeshConnected& mesh) {
    ChVector3d lo(1e9, 1e9, 1e9), hi(-1e9, -1e9, -1e9);
    for (const auto& v : mesh.GetCoordsVertices()) {
        for (int i = 0; i < 3; i++) {
            lo[i] = std::min(lo[i], v[i]);
            hi[i] = std::max(hi[i], v[i]);
        }
    }

    auto material = chrono_types::make_shared<ChContactMaterialSMC>();
    material->SetFriction(0.5f);
    material->SetRestitution(0.05f);
    material->SetYoungModulus(2e7f);

    const ChVector3d size = hi - lo;
    const ChVector3d mid = (lo + hi) * 0.5;
    const double split = lo.z() + 0.4 * size.z();

    auto lower = chrono_types::make_shared<ChCollisionShapeBox>(material, size.x(), size.y(), split - lo.z());
    auto cage = chrono_types::make_shared<ChCollisionShapeBox>(material, size.x() - 0.4, size.y() - 0.2, hi.z() - split);

    body->EnableCollision(false);
    body->AddCollisionShape(lower, ChFramed(ChVector3d(mid.x(), mid.y(), 0.5 * (lo.z() + split)), QUNIT));
    body->AddCollisionShape(cage, ChFramed(ChVector3d(mid.x(), mid.y(), 0.5 * (split + hi.z())), QUNIT));
    const double r = 0.08;
    for (int i = 0; i < 8; i++) {
        const bool top = i & 4;
        const double inX = top ? 0.2 : 0.0;   // match the narrower cage box
        const double inY = top ? 0.1 : 0.0;
        const ChVector3d p((i & 1) ? hi.x() - r - inX : lo.x() + r + inX,
                           (i & 2) ? hi.y() - r - inY : lo.y() + r + inY,
                           top ? hi.z() - r : lo.z() + r);
        body->AddCollisionShape(chrono_types::make_shared<ChCollisionShapeSphere>(material, r), ChFramed(p, QUNIT));
    }
    body->EnableCollision(true);
}

void Vehicle::Initialize(double step_size) {
    m_vehicle = chrono_types::make_shared<WheeledVehicle>(VehicleFile(kVehicleJson), ChContactMethod::SMC);
    m_vehicle->Initialize(ChCoordsys<>(ChVector3d(0, 0, kSpawnHeight), QUNIT));



    auto sys = m_vehicle->GetSystem();
    sys->SetCollisionSystemType(ChCollisionSystem::Type::BULLET);
    auto solver = chrono_types::make_shared<ChSolverSparseLU>();
    solver->UseSparsityPatternLearner(true);
    solver->LockSparsityPattern(true);
    sys->SetSolver(solver);
    //sys->SetNumThreads(1, 1, 1);
    //sys->GetSolver()->AsIterative()->SetMaxIterations(300);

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

    auto chassis = m_vehicle->GetChassisBody();
    auto frameMesh = LoadMesh(kFrameMesh);
    AddVisual(chassis, frameMesh, 0.55f, 0.8f, 0.4f);  // steel
    AddCollision(chassis, *frameMesh);
    AddVisual(chassis, LoadMesh(kPanelMesh), 0.3f);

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
