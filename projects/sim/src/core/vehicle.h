#pragma once

#include <memory>

#include "chrono_vehicle/ChDriver.h"
#include "chrono_vehicle/terrain/RigidTerrain.h"
#include "chrono_vehicle/wheeled_vehicle/vehicle/WheeledVehicle.h"

class Vehicle {
public:
    void Initialize(double step_size);

    void Synchronize(double time, const chrono::vehicle::DriverInputs& inputs, chrono::vehicle::RigidTerrain& terrain);
    void Advance(double step);

    chrono::vehicle::WheeledVehicle& GetVehicle() { return *m_vehicle; }
    chrono::ChSystem* GetSystem() { return m_vehicle->GetSystem(); }

private:
    std::shared_ptr<chrono::vehicle::WheeledVehicle> m_vehicle;
};

void InitVehicle(Vehicle& vehicle, double step_size);