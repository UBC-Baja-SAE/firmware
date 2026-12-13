#include "core/scene.h"

#include "chrono/physics/ChContactMaterialNSC.h"
#include "chrono_vehicle/ChVehicleDataPath.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr double kGroundSize = 2000.0;
constexpr float kGroundFriction = 0.9f;

void InitScene(RigidTerrain& terrain) {
    auto material = chrono_types::make_shared<ChContactMaterialNSC>();
    material->SetFriction(kGroundFriction);

    auto patch = terrain.AddPatch(material, CSYSNORM, kGroundSize, kGroundSize);
    patch->SetTexture(GetVehicleDataFile("terrain/textures/dirt.jpg"), 50, 50);

    terrain.Initialize();
}