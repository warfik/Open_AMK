#include "core/Expression.hpp"

#include <QVector>
#include <algorithm>
#include <cmath>

namespace openamk {

namespace {

class Parser {
public:
    explicit Parser(const QString& src) : m_src(src) {}

    bool parse(double& out, QString& err) {
        skipWs();
        if (atEnd()) {
            err = QStringLiteral("Empty expression");
            return false;
        }
        if (!parseAddSub(out, err)) return false;
        skipWs();
        if (!atEnd()) {
            err = QStringLiteral("Unexpected token near position %1").arg(m_pos + 1);
            return false;
        }
        if (!std::isfinite(out)) {
            err = QStringLiteral("Expression result is not finite");
            return false;
        }
        return true;
    }

private:
    bool atEnd() const { return m_pos >= m_src.size(); }
    QChar peek() const { return atEnd() ? QChar() : m_src.at(m_pos); }

    void skipWs() {
        while (!atEnd() && m_src.at(m_pos).isSpace()) ++m_pos;
    }

    bool match(QChar c) {
        skipWs();
        if (!atEnd() && m_src.at(m_pos) == c) {
            ++m_pos;
            return true;
        }
        return false;
    }

    bool parseAddSub(double& out, QString& err) {
        if (!parseMulDiv(out, err)) return false;
        while (true) {
            skipWs();
            const QChar op = peek();
            if (op != QLatin1Char('+') && op != QLatin1Char('-')) break;
            ++m_pos;
            double rhs = 0.0;
            if (!parseMulDiv(rhs, err)) return false;
            out = (op == QLatin1Char('+')) ? (out + rhs) : (out - rhs);
            if (!std::isfinite(out)) {
                err = QStringLiteral("Numeric overflow");
                return false;
            }
        }
        return true;
    }

    bool parseMulDiv(double& out, QString& err) {
        if (!parseUnary(out, err)) return false;
        while (true) {
            skipWs();
            const QChar op = peek();
            if (op != QLatin1Char('*') && op != QLatin1Char('/') && op != QLatin1Char('%')) break;
            ++m_pos;
            double rhs = 0.0;
            if (!parseUnary(rhs, err)) return false;
            if (op == QLatin1Char('*')) {
                out *= rhs;
            } else {
                if (rhs == 0.0) {
                    err = QStringLiteral("Division by zero");
                    return false;
                }
                out = (op == QLatin1Char('/')) ? (out / rhs) : std::fmod(out, rhs);
            }
            if (!std::isfinite(out)) {
                err = QStringLiteral("Numeric overflow");
                return false;
            }
        }
        return true;
    }

    bool parseUnary(double& out, QString& err) {
        if (++m_depth > 64) {
            err = QStringLiteral("Expression nesting too deep");
            return false;
        }
        const auto dec = [this] { --m_depth; };
        skipWs();
        if (match(QLatin1Char('+'))) {
            const bool ok = parseUnary(out, err);
            dec();
            return ok;
        }
        if (match(QLatin1Char('-'))) {
            const bool ok = parseUnary(out, err);
            out = -out;
            dec();
            return ok;
        }
        const bool ok = parsePrimary(out, err);
        dec();
        return ok;
    }

    bool parsePrimary(double& out, QString& err) {
        skipWs();
        if (atEnd()) {
            err = QStringLiteral("Unexpected end of expression");
            return false;
        }
        if (match(QLatin1Char('('))) {
            if (!parseAddSub(out, err)) return false;
            if (!match(QLatin1Char(')'))) {
                err = QStringLiteral("Missing closing ')'");
                return false;
            }
            return true;
        }

        // Function identifier
        if (peek().isLetter()) {
            const qsizetype start = m_pos;
            while (!atEnd() && (peek().isLetterOrNumber() || peek() == QLatin1Char('_'))) ++m_pos;
            const QString fn = m_src.mid(start, m_pos - start).toLower();
            if (!match(QLatin1Char('('))) {
                err = QStringLiteral("Unknown identifier '%1'").arg(fn);
                return false;
            }
            QVector<double> args;
            if (!match(QLatin1Char(')'))) {
                while (true) {
                    double v = 0.0;
                    if (!parseAddSub(v, err)) return false;
                    args.append(v);
                    if (match(QLatin1Char(')'))) break;
                    if (!match(QLatin1Char(','))) {
                        err = QStringLiteral("Expected ',' or ')' in %1()").arg(fn);
                        return false;
                    }
                    if (args.size() > 8) {
                        err = QStringLiteral("Too many arguments in %1()").arg(fn);
                        return false;
                    }
                }
            }
            return applyFunction(fn, args, out, err);
        }

        // Number literal
        const qsizetype start = m_pos;
        bool hasDigits = false;
        while (!atEnd() && peek().isDigit()) { ++m_pos; hasDigits = true; }
        if (!atEnd() && peek() == QLatin1Char('.')) {
            ++m_pos;
            while (!atEnd() && peek().isDigit()) { ++m_pos; hasDigits = true; }
        }
        if (hasDigits && !atEnd() && (peek() == QLatin1Char('e') || peek() == QLatin1Char('E'))) {
            ++m_pos;
            if (!atEnd() && (peek() == QLatin1Char('+') || peek() == QLatin1Char('-'))) ++m_pos;
            bool expDigits = false;
            while (!atEnd() && peek().isDigit()) { ++m_pos; expDigits = true; }
            if (!expDigits) {
                err = QStringLiteral("Malformed exponent");
                return false;
            }
        }
        if (!hasDigits) {
            err = QStringLiteral("Expected number at position %1").arg(m_pos + 1);
            return false;
        }
        bool ok = false;
        out = m_src.mid(start, m_pos - start).toDouble(&ok);
        if (!ok || !std::isfinite(out)) {
            err = QStringLiteral("Invalid number literal");
            return false;
        }
        return true;
    }

    static bool applyFunction(const QString& fn, const QVector<double>& args, double& out, QString& err) {
        auto need = [&](int n) {
            if (args.size() == n) return true;
            err = QStringLiteral("%1() expects %2 argument(s)").arg(fn).arg(n);
            return false;
        };
        if (fn == QStringLiteral("abs")) {
            if (!need(1)) return false;
            out = std::abs(args[0]);
            return true;
        }
        if (fn == QStringLiteral("round")) {
            if (!need(1)) return false;
            out = std::round(args[0]);
            return true;
        }
        if (fn == QStringLiteral("floor")) {
            if (!need(1)) return false;
            out = std::floor(args[0]);
            return true;
        }
        if (fn == QStringLiteral("ceil")) {
            if (!need(1)) return false;
            out = std::ceil(args[0]);
            return true;
        }
        if (fn == QStringLiteral("sqrt")) {
            if (!need(1)) return false;
            if (args[0] < 0.0) { err = QStringLiteral("sqrt() of negative number"); return false; }
            out = std::sqrt(args[0]);
            return true;
        }
        if (fn == QStringLiteral("min")) {
            if (!need(2)) return false;
            out = std::min(args[0], args[1]);
            return true;
        }
        if (fn == QStringLiteral("max")) {
            if (!need(2)) return false;
            out = std::max(args[0], args[1]);
            return true;
        }
        if (fn == QStringLiteral("pow")) {
            if (!need(2)) return false;
            out = std::pow(args[0], args[1]);
            if (!std::isfinite(out)) { err = QStringLiteral("Invalid pow() result"); return false; }
            return true;
        }
        if (fn == QStringLiteral("clamp")) {
            if (!need(3)) return false;
            double lo = args[1], hi = args[2];
            if (lo > hi) std::swap(lo, hi);
            out = std::clamp(args[0], lo, hi);
            return true;
        }
        if (fn == QStringLiteral("sin")) { if (!need(1)) return false; out = std::sin(args[0]); return true; }
        if (fn == QStringLiteral("cos")) { if (!need(1)) return false; out = std::cos(args[0]); return true; }
        if (fn == QStringLiteral("tan")) {
            if (!need(1)) return false;
            out = std::tan(args[0]);
            if (!std::isfinite(out)) { err = QStringLiteral("Invalid tan() result"); return false; }
            return true;
        }
        if (fn == QStringLiteral("asin")) {
            if (!need(1)) return false;
            if (args[0] < -1.0 || args[0] > 1.0) { err = QStringLiteral("asin() domain error"); return false; }
            out = std::asin(args[0]);
            return true;
        }
        if (fn == QStringLiteral("acos")) {
            if (!need(1)) return false;
            if (args[0] < -1.0 || args[0] > 1.0) { err = QStringLiteral("acos() domain error"); return false; }
            out = std::acos(args[0]);
            return true;
        }
        if (fn == QStringLiteral("atan")) { if (!need(1)) return false; out = std::atan(args[0]); return true; }
        if (fn == QStringLiteral("atan2")) { if (!need(2)) return false; out = std::atan2(args[0], args[1]); return true; }
        if (fn == QStringLiteral("sinh")) {
            if (!need(1)) return false;
            out = std::sinh(args[0]);
            if (!std::isfinite(out)) { err = QStringLiteral("sinh() overflow"); return false; }
            return true;
        }
        if (fn == QStringLiteral("cosh")) {
            if (!need(1)) return false;
            out = std::cosh(args[0]);
            if (!std::isfinite(out)) { err = QStringLiteral("cosh() overflow"); return false; }
            return true;
        }
        if (fn == QStringLiteral("tanh")) { if (!need(1)) return false; out = std::tanh(args[0]); return true; }
        if (fn == QStringLiteral("exp")) {
            if (!need(1)) return false;
            out = std::exp(args[0]);
            if (!std::isfinite(out)) { err = QStringLiteral("exp() overflow"); return false; }
            return true;
        }
        if (fn == QStringLiteral("log")) {
            if (!need(1)) return false;
            if (args[0] <= 0.0) { err = QStringLiteral("log() requires positive input"); return false; }
            out = std::log(args[0]);
            return true;
        }
        if (fn == QStringLiteral("log10")) {
            if (!need(1)) return false;
            if (args[0] <= 0.0) { err = QStringLiteral("log10() requires positive input"); return false; }
            out = std::log10(args[0]);
            return true;
        }
        if (fn == QStringLiteral("mod")) {
            if (!need(2)) return false;
            if (args[1] == 0.0) { err = QStringLiteral("mod() division by zero"); return false; }
            out = std::fmod(args[0], args[1]);
            return true;
        }
        err = QStringLiteral("Unknown function '%1'").arg(fn);
        return false;
    }

    const QString& m_src;
    qsizetype m_pos = 0;
    int m_depth = 0;
};

} // namespace

std::optional<double> ExpressionEvaluator::evaluate(const QString& expr, QString* errorOut) {
    Parser p(expr);
    double val = 0.0;
    QString err;
    if (!p.parse(val, err)) {
        if (errorOut) *errorOut = err;
        return std::nullopt;
    }
    return val;
}

QString ExpressionEvaluator::formatNumber(double v) {
    if (std::abs(v) < 9e18 && std::abs(v - std::round(v)) < 1e-9) {
        return QString::number(static_cast<qint64>(std::llround(v)));
    }
    return QString::number(v, 'g', 12);
}

} // namespace openamk
