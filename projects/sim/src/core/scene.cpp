#include "core/scene.h"

#include <string>

#include "chrono/assets/ChVisualShapeModelFile.h"
#include "chrono/physics/ChContactMaterialSMC.h"
#include "chrono_vehicle/ChVehicleDataPath.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr float kGroundFriction = 0.9f;
constexpr double kSweepSphereRadius = 0.005;  // smooths mesh edges for tire contact
constexpr const char* kTrackMesh = "dsdeserthills/track.obj";  // relative to the vehicle data path

void InitScene(RigidTerrain& terrain) {
    const std::string trackMesh = GetVehicleDataFile(kTrackMesh);
    auto material = chrono_types::make_shared<ChContactMaterialSMC>();
    material->SetFriction(kGroundFriction);
    // Collision only: RigidTerrain draws a mesh patch with a single material, so it can't show the track's textures.
    auto patch = terrain.AddPatch(material, CSYSNORM, trackMesh, true, kSweepSphereRadius, false);
    terrain.Initialize();

    // Visual: VSG loads the same OBJ with its track.mtl and per-material textures.
    patch->GetGroundBody()->AddVisualShape(chrono_types::make_shared<ChVisualShapeModelFile>(trackMesh));
}