// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

#include <cmath>

namespace TMS::RMHeelFix::SKEE::RotationCompat
{
    enum class Convention { Legacy, XYZ };

    inline constexpr double kDegrees = 180.0 / 3.14159265358979323846;
    inline constexpr double kSingularEpsilon = 5.0e-7;



    template <class Rotation, class Matrix>
    [[nodiscard]] Rotation ToNativeXYZ(const Matrix& legacyMatrix)
    {
        const auto& m = legacyMatrix.entry;
        const double cy = std::hypot(static_cast<double>(m[0][0]), static_cast<double>(m[0][1]));
        const double y = std::atan2(-static_cast<double>(m[0][2]), cy);
        double x = 0.0, z = 0.0;
        if (cy > kSingularEpsilon) {
            x = std::atan2(static_cast<double>(m[1][2]), static_cast<double>(m[2][2]));
            z = std::atan2(static_cast<double>(m[0][1]), static_cast<double>(m[0][0]));
        } else {

            x = std::atan2(y >= 0.0 ? static_cast<double>(m[1][0]) : -static_cast<double>(m[1][0]),
                           static_cast<double>(m[1][1]));
        }
        return { static_cast<float>(x * kDegrees), static_cast<float>(y * kDegrees), static_cast<float>(z * kDegrees) };
    }



    template <class Rotation, class Matrix>
    [[nodiscard]] Rotation FromStoredMatrix(const Matrix& matrix)
    {
        const auto& m = matrix.entry;
        const double ca = std::hypot(static_cast<double>(m[0][0]), static_cast<double>(m[2][0]));
        const double a = std::atan2(static_cast<double>(m[1][0]), ca);
        double h = 0.0, b = 0.0;
        if (ca > kSingularEpsilon) {
            h = std::atan2(-static_cast<double>(m[2][0]), static_cast<double>(m[0][0]));
            b = std::atan2(-static_cast<double>(m[1][2]), static_cast<double>(m[1][1]));
            if (ca < 0.1) {


                h = std::atan2(static_cast<double>(m[0][2]), static_cast<double>(m[2][2])) -
                    std::atan2(std::sin(a) * std::sin(b), std::cos(b));
                h = std::remainder(h, 360.0 / kDegrees);
            }
        } else {

            h = std::atan2(static_cast<double>(m[0][2]), static_cast<double>(m[2][2]));
        }
        return { static_cast<float>(h * kDegrees), static_cast<float>(a * kDegrees), static_cast<float>(b * kDegrees) };
    }
}
