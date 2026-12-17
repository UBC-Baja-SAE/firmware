#include "core/scene.h"

#include <string>

#include "chrono/physics/ChContactMaterialSMC.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr float kGroundFriction = 0.9f;
constexpr double kSweepSphereRadius = 0.005;  // smooths mesh edges for tire contact
inline const std::string kTrackMesh = std::string(SIM_ASSETS_DIR) + "dsdeserthills/track.obj";

void InitScene(RigidTerrain& terrain) {
    auto material = chrono_types::make_shared<ChContactMaterialSMC>();
    material->SetFriction(kGroundFriction);
    auto patch = terrain.AddPatch(material, CSYSNORM, kTrackMesh, true, kSweepSphereRadius, true);  // visualization
    terrain.Initialize();
}