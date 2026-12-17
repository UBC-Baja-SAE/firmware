#pragma once

#include <cmath>
#include <memory>
#include <vector>

#include "chrono/physics/ChBody.h"
#include "chrono/physics/ChBodyAuxRef.h"
#include "chrono/physics/ChShaft.h"
#include "chrono/physics/ChSystem.h"

// R key to restore every body and shaft to its captured state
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
            b.body->SetRot(b.rot);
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

// F key to level the car where it is, keeping its heading, with linkages in their spawn pose
class VehicleHome {
  public:
    void Capture(chrono::ChSystem& sys, std::shared_ptr<chrono::ChBodyAuxRef> chassis) {
        using namespace chrono;
        m_chassis = chassis;
        m_items.clear();
        const ChFramed c = chassis->GetFrameRefToAbs();
        const ChQuaterniond cinv = c.GetRot().GetInverse();
        for (auto& b : sys.GetBodies()) {
            if (b->IsFixed()) continue;
            Item it;
            it.body = b;
            it.aux = std::dynamic_pointer_cast<ChBodyAuxRef>(b);
            ChVector3d p;
            ChQuaterniond q;
            if (it.aux) {
                const ChFramed f = it.aux->GetFrameRefToAbs();
                p = f.GetPos();
                q = f.GetRot();
            } else {
                p = b->GetPos();
                q = b->GetRot();
            }
            it.rel_pos = cinv.Rotate(p - c.GetPos());
            it.rel_rot = cinv * q;
            m_items.push_back(it);
        }
    }

    void Place(double lift = 0.8) {
        using namespace chrono;
        const ChFramed ref = m_chassis->GetFrameRefToAbs();
        const ChVector3d fwd = ref.GetRot().Rotate(ChVector3d(1, 0, 0));
        const ChQuaterniond t_rot = QuatFromAngleZ(std::atan2(fwd.y(), fwd.x()));
        const ChVector3d t_pos = ref.GetPos() + ChVector3d(0, 0, lift);

        for (auto& it : m_items) {
            const ChVector3d p = t_pos + t_rot.Rotate(it.rel_pos);
            const ChQuaterniond q = t_rot * it.rel_rot;
            if (it.aux) {
                it.aux->SetFrameRefToAbs(ChFramed(p, q));
            } else {
                it.body->SetPos(p);
                it.body->SetRot(q);
            }
            it.body->ForceToRest();
        }
    }

  private:
    struct Item {
        std::shared_ptr<chrono::ChBody> body;
        std::shared_ptr<chrono::ChBodyAuxRef> aux;
        chrono::ChVector3d rel_pos;
        chrono::ChQuaterniond rel_rot;
    };
    std::shared_ptr<chrono::ChBodyAuxRef> m_chassis;
    std::vector<Item> m_items;
};