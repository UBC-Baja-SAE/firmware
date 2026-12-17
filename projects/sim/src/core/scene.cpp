#include "core/scene.h"

#include <string>

#include "chrono/assets/ChVisualShapeModelFile.h"
#include "chrono/physics/ChContactMaterialSMC.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr float kGroundFriction = 0.9f;
constexpr double kSweepSphereRadius = 0.005;  // smooths mesh edges for tire contact
inline const std::string kTrackMesh = std::string(SIM_ASSETS_DIR) + "dsdeserthills/track.obj";

void InitScene(RigidTerrain& terrain) {
    auto material = chrono_types::make_shared<ChContactMaterialSMC>();
    material->SetFriction(kGroundFriction);
    // Collision only: RigidTerrain draws a mesh patch with a single material, so it can't show the track's textures.
    auto patch = terrain.AddPatch(material, CSYSNORM, kTrackMesh, true, kSweepSphereRadius, false);
    terrain.Initialize();

    // Visual: VSG loads the same OBJ with its track.mtl and per-material textures.
    patch->GetGroundBody()->AddVisualShape(chrono_types::make_shared<ChVisualShapeModelFile>(kTrackMesh));
}