#include "core/ScriptIO.hpp"
#include "gui/Transfer.hpp"
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QSet>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace openamk;

namespace {

#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error(std::string("Line ") + std::to_string(__LINE__) + " " #expr); } while (false)

QByteArray png(Qt::GlobalColor color) {
    QImage image(9, 9, QImage::Format_ARGB32);
    image.fill(color);
    QBuffer buffer;
    REQUIRE(buffer.open(QIODevice::WriteOnly));
    REQUIRE(image.save(&buffer, "PNG"));
    return buffer.data();
}

Action step(ActionType type, QVariantMap params = {}) {
    Action a;
    a.type = type;
    a.params = params;
    return a;
}

Script sample() {
    Script script;
    script.name = "Фрагмент";
    script.embeddedImages = {{"target", png(Qt::green)}, {"marker", png(Qt::red)}};
    QVariantMap params{{"imageId", "target"}, {"neighborImageId", "marker"}, {"neighborMode", "required"},
                       {"rotation360", true}, {"neighborRadius", 46}, {"neighborCircularMask", true}};
    script.actions = {step(ActionType::Goto, {{"name", "start"}}),
                      step(ActionType::Label, {{"name", "start"}}),
                      step(ActionType::IfPictureExists, params),
                      step(ActionType::SearchPicture, params),
                      step(ActionType::EndIf)};
    script.actions[3].params["neighborMode"] = "excluded";
    script.actions[3].params["onlyMoving"] = true;
    script.actions[3].breakpoint = true;
    script.actions[3].comment = "Движущаяся цель";
    return script;
}

void selectionAndConflicts(const QString& path) {
    QString error;
    const Script expected = sample();
    Script source = expected;
    source.actions.insert(1, step(ActionType::SearchPicture, {{"imageId", "unused"}}));
    source.embeddedImages["unused"] = png(Qt::gray);
    REQUIRE(transfer::exportFile(path, source, {5, 3, 0, 4, 2, 4}, error));
    Script exported;
    REQUIRE(ScriptIO::loadFromFile(path, exported, &error));
    REQUIRE(ScriptIO::serializeToJson(exported) == ScriptIO::serializeToJson(expected));

    // Reserve an unresolved ID in the destination so importing a picture
    // cannot silently change what a pre-existing step will search for.
    Script dest;
    dest.name = "Документ";
    dest.actions = {step(ActionType::Comment), step(ActionType::SearchPicture, {{"imageId", "target_2"}})};
    dest.actions[0].id = expected.actions[0].id;
    dest.embeddedImages = {{"target", png(Qt::black)}, {"marker", png(Qt::blue)},
                           {"marker_2", expected.embeddedImages.value("marker")}};
    const Script original = dest;
    REQUIRE(transfer::importFile(path, dest, 1, error));
    REQUIRE(error.isEmpty());
    REQUIRE(dest.name == original.name && dest.actions.size() == 7);
    REQUIRE(dest.actions.first().id == original.actions.first().id);
    REQUIRE(dest.actions.last().id == original.actions.last().id);
    REQUIRE(!dest.embeddedImages.contains("target_2"));
    REQUIRE(dest.embeddedImages.size() == 4);
    for (auto it = original.embeddedImages.cbegin(); it != original.embeddedImages.cend(); ++it)
        REQUIRE(dest.embeddedImages.value(it.key()) == it.value());
    QSet<QString> ids;
    for (const auto& a : dest.actions) {
        REQUIRE(!a.id.isEmpty() && !ids.contains(a.id));
        ids.insert(a.id);
    }
    REQUIRE(dest.actions[1].type == ActionType::Goto && dest.actions[2].type == ActionType::Label);
    REQUIRE(dest.actions[1].params.value("name") == dest.actions[2].params.value("name"));
    for (int i : {3, 4}) {
        const auto& params = dest.actions.at(i).params;
        REQUIRE(params.value("imageId").toString() == "target_3");
        REQUIRE(params.value("neighborImageId").toString() == "marker_2");
        REQUIRE(params.value("neighborMode") == expected.actions.at(i - 1).params.value("neighborMode"));
        REQUIRE(params.value("rotation360").toBool() && params.value("neighborCircularMask").toBool());
        REQUIRE(params.value("neighborRadius").toInt() == 46);
    }
    REQUIRE(dest.actions[4].breakpoint && dest.actions[4].params.value("onlyMoving").toBool());
    REQUIRE(dest.embeddedImages.value("target_3") == expected.embeddedImages.value("target"));
}

void rejectBadInput(const QString& path) {
    QString error;
    Script dest = sample();
    const auto before = ScriptIO::serializeToJson(dest);
    auto reject = [&](int pos) {
        error.clear();
        REQUIRE(!transfer::importFile(path, dest, pos, error));
        REQUIRE(!error.isEmpty());
        REQUIRE(ScriptIO::serializeToJson(dest) == before);
    };
    reject(0); // nonexistent file
    REQUIRE(ScriptIO::saveToFile(path, Script{}, &error));
    reject(0);
    Script fragment = sample();
    fragment.actions[1].params["name"] = " start ";
    fragment.embeddedImages["target"] = png(Qt::yellow);
    REQUIRE(ScriptIO::saveToFile(path, fragment, &error));
    reject(1); // duplicate label, after the new image was processed
    fragment.actions[1].params["name"] = "  ";
    REQUIRE(ScriptIO::saveToFile(path, fragment, &error));
    reject(1);
    fragment.actions[1].enabled = false;
    REQUIRE(ScriptIO::saveToFile(path, fragment, &error));
    reject(-1);
    reject(int(dest.actions.size()) + 1);
    Script copy = dest;
    REQUIRE(transfer::importFile(path, copy, int(copy.actions.size()), error));
    fragment.embeddedImages.remove("marker");
    REQUIRE(ScriptIO::saveToFile(path, fragment, &error));
    reject(0); // must not use the marker already in dest
    fragment.embeddedImages["marker"] = "damaged PNG";
    REQUIRE(ScriptIO::saveToFile(path, fragment, &error));
    reject(0);

    REQUIRE(ScriptIO::saveToFile(path, dest, &error));
    REQUIRE(!transfer::exportFile(path, dest, {}, error));
    REQUIRE(!transfer::exportFile(path, dest, {-1}, error));
    REQUIRE(!transfer::exportFile(path, dest, {0, 5}, error));
    REQUIRE(!transfer::exportFile(path, fragment, {3}, error));
    fragment.actions[3].params.remove("neighborImageId");
    REQUIRE(!transfer::exportFile(path, fragment, {3}, error));
    fragment.actions[2].params.remove("imageId");
    REQUIRE(!transfer::exportFile(path, fragment, {2}, error));
    QFile file(path);
    REQUIRE(file.open(QIODevice::ReadOnly));
    REQUIRE(file.readAll() == before);
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        selectionAndConflicts(dir.filePath("Выбор шагов.oamk"));
        rejectBadInput(dir.filePath("invalid.oamk"));
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
