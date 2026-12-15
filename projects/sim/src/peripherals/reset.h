#pragma once

#include <memory>
#include <vector>

#include "chrono/physics/ChBody.h"
#include "chrono/physics/ChShaft.h"
#include "chrono/physics/ChSystem.h"

class SystemSnapshot {
public:
    void Capture(chrono::ChSystem& sys) {
        m_bodies.clear();
        m_shafts.clear();
        auto& assembly = sys.GetAssembly();
        for (auto& b : assembly.GetBodies())
            m_bodies.push_back({b, b->GetPos(), b->GetRot(), b->GetPosDt(), b->GetAngVelParent()});
        for (auto& s : assembly.GetShafts())
            m_shafts.push_back({s, s->GetPos(), s->GetPosDt()});
    }

    void Restore(chrono::ChSystem&) const {
        for (auto& b : m_bodies) {
            b.body->SetPos(b.pos);
            b.body->SetRot(b.rot);  // before the angular velocity setter
            b.body->SetPosDt(b.vel);
            b.body->SetAngVelParent(b.omega);
        }
        for (auto& s : m_shafts) {
            s.shaft->SetPos(s.pos);
            s.shaft->SetPosDt(s.vel);
        }
    }

private:
    struct BodyState {
        std::shared_ptr<chrono::ChBody> body;
        chrono::ChVector3d pos;
        chrono::ChQuaterniond rot;
        chrono::ChVector3d vel, omega;
    };
    struct ShaftState {
        std::shared_ptr<chrono::ChShaft> shaft;
        double pos, vel;
    };
    std::vector<BodyState> m_bodies;
    std::vector<ShaftState> m_shafts;
};