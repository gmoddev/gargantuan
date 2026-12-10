#include <gargantuan/math/EasingCurves.hpp>

#include <cmath>

namespace gargantuan::EasingCurves {
namespace {
using Style = Enums::EasingStyle;
using Direction = Enums::EasingDirection;
using Curve = std::function<float(float)>;

constexpr float Pi = 3.14159265358979323846f;
constexpr float BackShape = 1.70158f;

float Power(float X, unsigned Degree) {
    float Result = 1.0f;
    for (unsigned Index = 0; Index < Degree; ++Index) {
        Result *= X;
    }
    return Result;
}

float BackIn(float X, float Shape) {
    return X * X * ((Shape + 1.0f) * X - Shape);
}

float BounceOut(float X) {
    // Flight acceleration fixes all four arcs once first impact is 4/11.
    constexpr float Curvature = 121.0f / 16.0f;
    float Center;
    float ReboundHeight;
    if (X < 4.0f / 11.0f) {
        Center = 0.0f;
        ReboundHeight = 1.0f;
    } else if (X < 8.0f / 11.0f) {
        Center = 6.0f / 11.0f;
        ReboundHeight = 1.0f / 4.0f;
    } else if (X < 10.0f / 11.0f) {
        Center = 9.0f / 11.0f;
        ReboundHeight = 1.0f / 16.0f;
    } else {
        Center = 21.0f / 22.0f;
        ReboundHeight = 1.0f / 64.0f;
    }
    const float Offset = X - Center;
    return 1.0f - ReboundHeight + Curvature * Offset * Offset;
}

float ElasticOut(float X) {
    return 1.0f - std::pow(2.0f, -10.0f * X)
        * std::cos((20.0f * Pi / 3.0f) * X);
}

Curve Reflect(const Curve& Out) {
    return [Out](float X) { return 1.0f - Out(1.0f - X); };
}

Curve Join(const Curve& In, const Curve& Out) {
    return [In, Out](float X) {
        return X < 0.5f ? 0.5f * In(2.0f * X)
            : 0.5f * (1.0f + Out(2.0f * X - 1.0f));
    };
}

void AddOut(CurveMap& Map, Style Which, const Curve& Out) {
    const Curve In = Reflect(Out);
    Map.emplace(Which, CurveMap::mapped_type{
        {Direction::In, In}, {Direction::Out, Out},
        {Direction::InOut, Join(In, Out)}});
}

void AddPower(CurveMap& Map, Style Which, unsigned Degree) {
    const Curve In = [Degree](float X) { return Power(X, Degree); };
    const Curve Out = [In](float X) { return 1.0f - In(1.0f - X); };
    Map.emplace(Which, CurveMap::mapped_type{
        {Direction::In, In}, {Direction::Out, Out},
        {Direction::InOut, Join(In, Out)}});
}

CurveMap BuildCurves() {
    CurveMap Map;
    AddPower(Map, Style::Linear, 1);
    AddPower(Map, Style::Quad, 2);
    AddPower(Map, Style::Cubic, 3);
    AddPower(Map, Style::Quart, 4);
    AddPower(Map, Style::Quint, 5);
    AddOut(Map, Style::Sine, [](float X) { return std::sin(Pi * X / 2.0f); });
    AddOut(Map, Style::Circular, [](float X) {
        const float Offset = X - 1.0f;
        return std::sqrt(1.0f - Offset * Offset);
    });
    AddOut(Map, Style::Bounce, BounceOut);
    AddOut(Map, Style::Elastic, ElasticOut);

    // Preserve the raw exponential endpoints, including 2^-10 at In(0).
    const Curve ExponentialIn = [](float X) {
        return std::pow(2.0f, 10.0f * (X - 1.0f));
    };
    const Curve ExponentialOut = [](float X) {
        return 1.0f - std::pow(2.0f, -10.0f * X);
    };
    Map.emplace(Style::Exponential, CurveMap::mapped_type{
        {Direction::In, ExponentialIn}, {Direction::Out, ExponentialOut},
        {Direction::InOut, Join(ExponentialIn, ExponentialOut)}});

    const Curve Back = [](float X) { return BackIn(X, BackShape); };
    const Curve BackOut = [Back](float X) { return 1.0f - Back(1.0f - X); };
    const Curve BackHalf = [](float X) { return BackIn(X, BackShape * 1.525f); };
    const Curve BackHalfOut = [BackHalf](float X) {
        return 1.0f - BackHalf(1.0f - X);
    };
    Map.emplace(Style::Back, CurveMap::mapped_type{
        {Direction::In, Back}, {Direction::Out, BackOut},
        {Direction::InOut, Join(BackHalf, BackHalfOut)}});
    return Map;
}
} // namespace

const CurveMap CURVES = BuildCurves();

float CalculateAlpha(float X, Enums::EasingStyle Style, Enums::EasingDirection Direction) {
    if (X == 0.0f || X == 1.0f) {
        return X;
    }
    return CURVES.at(Style).at(Direction)(X);
}
} // namespace gargantuan::EasingCurves
