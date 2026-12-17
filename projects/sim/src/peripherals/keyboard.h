#pragma once

#include <algorithm>

#include <vsg/all.h>

#include "chrono_vehicle/ChDriver.h"

class KeyboardDriver : public vsg::Inherit<vsg::Visitor, KeyboardDriver> {
public:
    void apply(vsg::KeyPressEvent& ev) override { SetKey(ev.keyBase, true); }
    void apply(vsg::KeyReleaseEvent& ev) override { SetKey(ev.keyBase, false); }

    void Advance(double dt) {
        Approach(m_inputs.m_throttle, m_w ? 1.0 : 0.0, 3.0 * dt);
        Approach(m_inputs.m_braking, m_s ? 1.0 : 0.0, 4.0 * dt);
        const double steer = (m_a ? 1.0 : 0.0) - (m_d ? 1.0 : 0.0);
        Approach(m_inputs.m_steering, steer, (steer == 0.0 ? 4.0 : 2.0) * dt);
    }

    const chrono::vehicle::DriverInputs& GetInputs() const { return m_inputs; }
    bool ConsumeReset() { const bool r = m_reset; m_reset = false; return r; }
    bool ConsumeRight() { const bool r = m_right; m_right = false; return r; }
    void Reset() { m_inputs = {}; }

private:
    void SetKey(vsg::KeySymbol key, bool down) {
        if (key == vsg::KEY_w) m_w = down;
        if (key == vsg::KEY_s) m_s = down;
        if (key == vsg::KEY_a) m_a = down;
        if (key == vsg::KEY_d) m_d = down;
        if (key == vsg::KEY_r) {
            if (down && !m_r) m_reset = true;  // ignore key-repeat
            m_r = down;
        }
        if (key == vsg::KEY_f) {
            if (down && !m_f) m_right = true;  // ignore key-repeat
            m_f = down;
        }
    }

    static void Approach(double& value, double target, double max_change) {
        value += std::clamp(target - value, -max_change, max_change);
    }

    bool m_w = false, m_a = false, m_s = false, m_d = false;
    bool m_r = false, m_reset = false;
    bool m_f = false, m_right = false;
    chrono::vehicle::DriverInputs m_inputs = {};
};