// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace gargantuan::Spring {
// Closed-form solution of x'' + 2*zeta*omega*x' + omega^2*(x-goal)=0.
// No timestep subdivision or imported coefficient implementation.
inline std::pair<double,double> Step(double Position, double Velocity, double Goal,
    double Frequency, double Damping, double Delta) {
    if (!std::isfinite(Position) || !std::isfinite(Velocity) || !std::isfinite(Goal) ||
        !std::isfinite(Frequency) || Frequency < 0.0001 || Frequency > 1000 ||
        !std::isfinite(Damping) || Damping < 0 || Damping > 100 || !std::isfinite(Delta) || Delta < 0)
        throw std::invalid_argument("[Reactive:Spring] Invalid value, frequency, damping or delta");
    if (Delta == 0) return {Position, Velocity};
    const double Omega = 2 * std::numbers::pi * Frequency;
    const double Y = Position - Goal;
    double NextY, NextV;
    if (Damping <= 1) {
        const double A = Damping * Omega;
        const double E = std::exp(-A * Delta);
        if (E == 0) return {Goal, 0};
        const double B = Omega * std::sqrt((1-Damping)*(1+Damping));
        const double Angle = B * Delta;
        const double C = std::cos(Angle);
        const double S = Delta * (std::abs(Angle) < 1e-4
            ? 1 - Angle*Angle/6 + Angle*Angle*Angle*Angle/120 : std::sin(Angle)/Angle);
        NextY = E * ((C+A*S)*Y + S*Velocity);
        NextV = E * ((C-A*S)*Velocity - Omega*Omega*S*Y);
    } else {
        const double Sum = Damping + std::sqrt((Damping-1)*(Damping+1));
        const double Slow = -Omega/Sum, Fast = -Omega*Sum;
        const double ESlow = std::exp(Slow*Delta), EFast = std::exp(Fast*Delta);
        if (ESlow == 0) return {Goal, 0};
        const double S = ESlow * -std::expm1((Fast-Slow)*Delta)/(Slow-Fast);
        NextY = ESlow*Y + S*(Velocity-Slow*Y);
        NextV = EFast*Velocity + Slow*S*(Velocity-Fast*Y);
    }
    const double NextPosition = Goal + NextY;
    if (!std::isfinite(NextPosition) || !std::isfinite(NextV))
        throw std::invalid_argument("[Reactive:Spring] Numerical range exceeded");
    return {NextPosition, NextV};
}
}
