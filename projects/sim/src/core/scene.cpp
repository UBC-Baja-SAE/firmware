#include "core/scene.h"

#include <string>

#include "chrono/physics/ChContactMaterialNSC.h"

using namespace chrono;
using namespace chrono::vehicle;

constexpr float kGroundFriction = 0.9f;
inline const std::string kHeightmapFile =
    "/Users/bfrzn/git/firmware/projects/sim/src/assets/world/jumps.bmp";

// Physical dimensions of the patch in Chrono world units (meters)
constexpr double kTrackLength = 120.0;  // along +X
constexpr double kTrackWidth  = 40.0;   // along +Y
constexpr double kHeightMin   = 0.0;    // elevation at pixel value 0 (black)
constexpr double kHeightMax   = 3.0;    // elevation at pixel value 255 (white)

void InitScene(RigidTerrain& terrain) {
    auto material = chrono_types::make_shared<ChContactMaterialNSC>();
    material->SetFriction(kGroundFriction);

    terrain.AddPatch(
        material,
        CSYSNORM,
        kHeightmapFile,
        kTrackLength,
        kTrackWidth,
        kHeightMin,
        kHeightMax,
        true,   // connected_mesh
        0.005,  // sweep_sphere_radius (smooths sharp grid edges for tire contact)
        true    // visualization
    );

    terrain.Initialize();
}