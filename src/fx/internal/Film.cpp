module;

#include <glm/glm.hpp>

#include <cmath>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr double kPi = 3.14159265358979323846;

        /// `angle` moved by whole turns into (-pi, pi].
        double WrapAngle(double angle) {
            angle = std::fmod(angle + kPi, 2.0 * kPi);
            if (angle <= 0.0) angle += 2.0 * kPi;
            return angle - kPi;
        }
    }

    void DampedAxis::Step(double target, double smoothSeconds, double dt) {
        if (!(dt > 0.0)) return;
        if (!(smoothSeconds > 0.0)) {
            Reset(target);
            return;
        }
        // x'' = -w^2 x - 2 w x' with x = value - target: x(t) = (x0 + (v0 + w x0) t) e^(-wt).
        const double w = 2.0 / smoothSeconds;
        const double x0 = value - target;
        const double c = velocity + w * x0;
        const double e = std::exp(-w * dt);
        const double x = (x0 + c * dt) * e;
        const double v = (velocity - w * c * dt) * e;
        if (x0 == 0.0 && velocity == 0.0) return;
        if (x0 != 0.0 && x * x0 <= 0.0) {
            Reset(target);   // this step reaches or passes the target: stop on it
            return;
        }
        value = target + x;
        velocity = v;
    }

    FilmPose FilmCamera::Update(const FilmPose& target, double dt, double smoothSeconds) {
        const glm::dvec3 now(m_X.value, m_Y.value, m_Z.value);
        if (!m_Started || glm::length(target.position - now) > kFilmSnapMetres) {
            m_Started = true;
            m_X.Reset(target.position.x);
            m_Y.Reset(target.position.y);
            m_Z.Reset(target.position.z);
            m_Yaw.Reset(static_cast<double>(target.yaw));
            m_Pitch.Reset(static_cast<double>(target.pitch));
            return Pose();
        }
        m_X.Step(target.position.x, smoothSeconds, dt);
        m_Y.Step(target.position.y, smoothSeconds, dt);
        m_Z.Step(target.position.z, smoothSeconds, dt);
        // The raw yaw is followed by the shortest way round: its value near the smoothed one.
        const double yawTarget = m_Yaw.value + WrapAngle(static_cast<double>(target.yaw) - m_Yaw.value);
        m_Yaw.Step(yawTarget, smoothSeconds, dt);
        m_Pitch.Step(static_cast<double>(target.pitch), smoothSeconds, dt);
        return Pose();
    }

    FilmPose FilmCamera::Pose() const {
        return FilmPose{glm::dvec3(m_X.value, m_Y.value, m_Z.value), static_cast<float>(m_Yaw.value), static_cast<float>(m_Pitch.value)};
    }

    glm::dvec3 FilmLeash(const glm::dvec3& position, const glm::dvec3& boxMin, const glm::dvec3& boxMax, double margin) {
        glm::dvec3 out = position;
        for (int a = 0; a < 3; ++a) {
            const double lo = boxMin[a] + margin, hi = boxMax[a] - margin;
            out[a] = lo > hi ? 0.5 * (boxMin[a] + boxMax[a]) : std::fmin(std::fmax(position[a], lo), hi);
        }
        return out;
    }
}
