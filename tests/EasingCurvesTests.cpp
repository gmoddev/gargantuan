#include <gargantuan/math/EasingCurves.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using Style = gargantuan::Enums::EasingStyle;
using Direction = gargantuan::Enums::EasingDirection;
using gargantuan::EasingCurves::CalculateAlpha;

void Check(bool Condition, const char* Message) {
    if (!Condition) {
        throw std::runtime_error(Message);
    }
}

void Near(float Actual, float Expected) {
    Check(std::isfinite(Actual) && std::abs(Actual - Expected) <= 2.0e-5f,
        "Curve differs from mathematical expectation");
}

void Run() {
    constexpr std::array<Style, 11> Styles = {
        Style::Linear, Style::Sine, Style::Back, Style::Quad, Style::Quart,
        Style::Quint, Style::Bounce, Style::Elastic, Style::Exponential,
        Style::Circular, Style::Cubic};
    constexpr std::array<Direction, 3> Directions = {
        Direction::In, Direction::Out, Direction::InOut};
    Check(gargantuan::EasingCurves::CURVES.size() == Styles.size(), "Missing style");
    for (Style Which : Styles) {
        Check(gargantuan::EasingCurves::CURVES.at(Which).size() == 3,
            "Missing direction");
        for (Direction Way : Directions) {
            Check(CalculateAlpha(0.0f, Which, Way) == 0.0f,
                "Public zero endpoint must be exact");
            Check(CalculateAlpha(1.0f, Which, Way) == 1.0f,
                "Public one endpoint must be exact");
        }
        for (int Index = 0; Index <= 100; ++Index) {
            const float X = static_cast<float>(Index) / 100.0f;
            Near(CalculateAlpha(X, Which, Direction::In),
                1.0f - CalculateAlpha(1.0f - X, Which, Direction::Out));
            Near(CalculateAlpha(X, Which, Direction::InOut),
                1.0f - CalculateAlpha(1.0f - X, Which, Direction::InOut));
            for (Direction Way : Directions) {
                if (Index != 0 && Index != 100) {
                    Near(CalculateAlpha(X, Which, Way),
                        gargantuan::EasingCurves::CURVES.at(Which).at(Way)(X));
                }
            }
        }
    }

    constexpr std::array<Style, 5> Powers = {
        Style::Linear, Style::Quad, Style::Cubic, Style::Quart, Style::Quint};
    for (unsigned Index = 0; Index < Powers.size(); ++Index) {
        Near(CalculateAlpha(0.25f, Powers[Index], Direction::In),
            std::pow(0.25f, static_cast<float>(Index + 1)));
    }
    Near(CalculateAlpha(0.25f), 0.25f);
    Near(CalculateAlpha(0.5f, Style::Sine, Direction::Out), std::sqrt(0.5f));
    Near(CalculateAlpha(0.5f, Style::Circular, Direction::In),
        1.0f - std::sqrt(0.75f));
    Near(CalculateAlpha(0.25f, Style::Back, Direction::In),
        (1.70158f + 1.0f) / 64.0f - 1.70158f / 16.0f);
    const float HalfShape = 1.70158f * 1.525f;
    Near(CalculateAlpha(0.25f, Style::Back, Direction::InOut),
        0.5f * ((HalfShape + 1.0f) / 8.0f - HalfShape / 4.0f));

    // Impacts return to the destination; successive apex deficits quarter.
    for (float Contact : {4.0f / 11.0f, 8.0f / 11.0f, 10.0f / 11.0f, 1.0f}) {
        Near(CalculateAlpha(Contact, Style::Bounce, Direction::Out), 1.0f);
        Near(CalculateAlpha(Contact - 1.0e-6f, Style::Bounce, Direction::Out), 1.0f);
        Near(CalculateAlpha(Contact + 1.0e-6f, Style::Bounce, Direction::Out), 1.0f);
    }
    Near(CalculateAlpha(6.0f / 11.0f, Style::Bounce, Direction::Out), 0.75f);
    Near(CalculateAlpha(9.0f / 11.0f, Style::Bounce, Direction::Out), 15.0f / 16.0f);
    Near(CalculateAlpha(21.0f / 22.0f, Style::Bounce, Direction::Out), 63.0f / 64.0f);
    Near(gargantuan::EasingCurves::CURVES.at(Style::Exponential).at(Direction::In)(0.0f),
        1.0f / 1024.0f);
    Near(gargantuan::EasingCurves::CURVES.at(Style::Exponential).at(Direction::Out)(1.0f),
        1023.0f / 1024.0f);
    Near(gargantuan::EasingCurves::CURVES.at(Style::Elastic).at(Direction::Out)(0.0f), 0.0f);
    Near(gargantuan::EasingCurves::CURVES.at(Style::Elastic).at(Direction::Out)(1.0f),
        1.0f + 1.0f / 2048.0f);
    Near(CalculateAlpha(0.15f, Style::Elastic, Direction::Out),
        1.0f + std::pow(2.0f, -1.5f));
    Near(CalculateAlpha(-0.5f, Style::Linear, Direction::In), -0.5f);
    Near(CalculateAlpha(1.5f, Style::Quad, Direction::In), 2.25f);

    for (float Endpoint : {0.0f, 1.0f}) {
        Check(CalculateAlpha(Endpoint, static_cast<Style>(999), Direction::Out) == Endpoint,
            "Endpoint must bypass invalid style lookup");
        Check(CalculateAlpha(Endpoint, Style::Linear, static_cast<Direction>(999)) == Endpoint,
            "Endpoint must bypass invalid direction lookup");
        Check(CalculateAlpha(Endpoint, static_cast<Style>(999), static_cast<Direction>(999))
            == Endpoint, "Endpoint must bypass both invalid enum lookups");
    }

    bool StyleRejected = false;
    try { CalculateAlpha(0.5f, static_cast<Style>(999), Direction::Out); }
    catch (const std::out_of_range&) { StyleRejected = true; }
    Check(StyleRejected, "Unsupported style must throw out_of_range");
    bool DirectionRejected = false;
    try { CalculateAlpha(0.5f, Style::Linear, static_cast<Direction>(999)); }
    catch (const std::out_of_range&) { DirectionRejected = true; }
    Check(DirectionRejected, "Unsupported direction must throw out_of_range");
}
}

int main() {
    try {
        Run();
        std::cout << "[Math:EasingCurves] Independent mathematical checks passed\n";
        return 0;
    } catch (const std::exception& Error) {
        std::cerr << "[Math:EasingCurves] " << Error.what() << '\n';
        return 1;
    }
}
