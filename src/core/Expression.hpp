#pragma once

#include <QString>
#include <optional>

namespace openamk {

// Safe recursive-descent arithmetic & math function evaluator.
// Supports +, -, *, /, %, unary +/-, parentheses, and functions:
//   abs, min, max, round, floor, ceil, clamp, pow, sqrt
class ExpressionEvaluator {
public:
    static std::optional<double> evaluate(const QString& expr, QString* errorOut = nullptr);
    static QString formatNumber(double value);
};

} // namespace openamk
