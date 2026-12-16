#include "core/scene.h"

#include <string>

#include "chrono/physics/ChContactMaterialNSC.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr float kGroundFriction = 0.9f;
constexpr double kSweepSphereRadius = 0.005;  // smooths mesh edges for tire contact
inline const std::string kTrackMesh = std::string(SIM_ASSETS_DIR) + "dsdeserthills/track.obj";

void InitScene(RigidTerrain& terrain) {
    auto material = chrono_types::make_shared<ChContactMaterialNSC>();
    material->SetFriction(kGroundFriction);

    auto patch = terrain.AddPatch(material, CSYSNORM, kTrackMesh,
                                  true,  // connected_mesh
                                  kSweepSphereRadius,
                                  true);  // visualization
    patch->SetColor(ChColor(0.55f, 0.45f, 0.33f));

    terrain.Initialize();
}