#include "gui/Transfer.hpp"
#include "core/Localization.hpp"
#include "core/ScriptIO.hpp"

#include <QFileDialog>
#include <QHash>
#include <QImage>
#include <QMessageBox>
#include <QSet>
#include <algorithm>
#include <utility>

namespace openamk {
namespace {

constexpr const char* imageKeys[] = {"imageId", "neighborImageId"};

QString noSteps() {
    return T("There are no steps to transfer.", "Нет шагов для переноса.",
             "Es sind keine Schritte zum Übertragen vorhanden.");
}

// Resolve against the source alone. A same-named image in the destination
// must never mask a missing or damaged image in the imported file.
bool collectImages(const Script& source, Script& part, QString& error) {
    for (qsizetype i = 0; i < part.actions.size(); ++i) {
        const auto& a = part.actions.at(i);
        const bool picture = a.type == ActionType::SearchPicture || a.type == ActionType::IfPictureExists;
        const auto mode = a.params.value("neighborMode").toString();
        for (auto key : imageKeys) {
            const auto id = a.params.value(key).toString();
            const bool needed = picture && (key == imageKeys[0] || mode == "required" || mode == "excluded");
            if (id.isEmpty() && !needed) continue;
            if (part.embeddedImages.contains(id)) continue;
            const auto data = source.embeddedImages.value(id);
            if (id.isEmpty() || data.isEmpty() || QImage::fromData(data, "PNG").isNull()) {
                error = T("Missing or damaged image at step %1 (%2).",
                          "В шаге %1 отсутствует или повреждено изображение (%2).",
                          "Fehlendes oder beschädigtes Bild in Schritt %1 (%2).")
                            .arg(i + 1).arg(QString::fromLatin1(key));
                return false;
            }
            part.embeddedImages.insert(id, data);
        }
    }
    return true;
}

void showError(QWidget* parent, const QString& title, const QString& error) {
    QMessageBox box(QMessageBox::Warning, title, QString(), QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    box.setText(error);
    box.exec();
}

} // namespace

bool transfer::exportFile(const QString& path, const Script& script, QList<int> rows, QString& error) {
    error.clear();
    if (rows.isEmpty()) {
        error = noSteps();
        return false;
    }
    std::sort(rows.begin(), rows.end());
    if (rows.first() < 0 || rows.last() >= script.actions.size()) {
        error = T("Invalid selection.", "Недопустимое выделение.", "Ungültige Auswahl.");
        return false;
    }
    Script part;
    part.name = script.name;
    part.version = script.version;
    const auto end = std::unique(rows.begin(), rows.end());
    for (auto it = rows.cbegin(); it != end; ++it) part.actions.append(script.actions.at(*it));
    return collectImages(script, part, error) && ScriptIO::saveToFile(path, part, &error);
}

bool transfer::importFile(const QString& path, Script& draft, int pos, QString& error) {
    Script source;
    if (!ScriptIO::loadFromFile(path, source, &error)) return false;
    return insertSteps(std::move(source),draft,pos,error);
}

bool transfer::insertSteps(Script source, Script& draft, int pos, QString& error) {
    error.clear();
    if (pos < 0 || pos > draft.actions.size()) {
        error = T("Invalid insertion point.", "Недопустимая позиция вставки.", "Ungültige Einfügeposition.");
        return false;
    }
    if (source.actions.isEmpty()) {
        error = noSteps();
        return false;
    }
    Script part;
    part.actions = std::move(source.actions);
    if (!collectImages(source, part, error)) return false;

    QSet<QString> ids, labels, reserved;
    for (const auto& a : std::as_const(draft.actions)) {
        ids.insert(a.id);
        if (a.enabled && a.type == ActionType::Label)
            labels.insert(a.params.value("name").toString().trimmed());
        for (auto key : imageKeys) {
            const auto id = a.params.value(key).toString();
            if (!id.isEmpty()) reserved.insert(id);
        }
    }
    // Keep the new document private until all conflicts have been resolved.
    Script result = draft;
    QHash<QString, QString> remap;
    for (auto it = part.embeddedImages.cbegin(); it != part.embeddedImages.cend(); ++it) {
        const auto original = it.key();
        auto id = original;
        int suffix = 1;
        while (result.embeddedImages.value(id) != it.value() &&
               (result.embeddedImages.contains(id) || reserved.contains(id) ||
                (id != original && part.embeddedImages.contains(id)))) {
            id = original + '_' + QString::number(++suffix);
        }
        if (id != original) remap.insert(original, id);
        result.embeddedImages.insert(id, it.value());
    }
    for (auto& a : part.actions) {
        while (a.id.isEmpty() || ids.contains(a.id))
            a.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        ids.insert(a.id);
        for (auto key : imageKeys) {
            const auto it = remap.constFind(a.params.value(key).toString());
            if (it != remap.cend()) a.params.insert(key, it.value());
        }
        if (a.enabled && a.type == ActionType::Label) {
            const auto name = a.params.value("name").toString().trimmed();
            if (name.isEmpty()) {
                error = T("A label in the imported steps has no name.",
                          "В импортируемых шагах есть метка без имени.",
                          "Eine Sprungmarke in den importierten Schritten hat keinen Namen.");
                return false;
            }
            // A Goto target can be computed at runtime. Renaming a label silently
            // could redirect a jump to a different step in the original document.
            if (labels.contains(name)) {
                error = T("Duplicate label “%1”. Rename it and its jumps before importing.",
                          "Метка «%1» повторяется. Перед импортом переименуйте её и исправьте переходы.",
                          "Doppelte Sprungmarke „%1“. Vor dem Import die Marke und Sprünge anpassen.").arg(name);
                return false;
            }
            labels.insert(name);
        }
    }
    result.actions = {};
    result.actions.reserve(draft.actions.size() + part.actions.size());
    for (int i = 0; i < pos; ++i) result.actions.append(draft.actions.at(i));
    result.actions.append(std::move(part.actions));
    for (qsizetype i = pos; i < draft.actions.size(); ++i) result.actions.append(draft.actions.at(i));
    draft = std::move(result);
    return true;
}

bool importSteps(QWidget* parent, Script& draft, int pos) {
    const auto title = T("Import steps", "Импорт шагов", "Schritte importieren");
    const auto path = QFileDialog::getOpenFileName(parent, title, {}, "OpenAMK / AMaK (*.oamk *.amk)");
    if (path.isEmpty()) return false;
    QString error;
    if (transfer::importFile(path, draft, pos, error)) return true;
    showError(parent, title, error);
    return false;
}

bool exportSteps(QWidget* parent, const Script& script, const QList<int>& rows) {
    const auto title = T("Export selected steps", "Экспорт выделенных шагов", "Ausgewählte Schritte exportieren");
    QFileDialog dialog(parent, title, {}, "OpenAMK (*.oamk)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("oamk");
    if (!dialog.exec() || dialog.selectedFiles().isEmpty()) return false;
    QString error;
    if (transfer::exportFile(dialog.selectedFiles().first(), script, rows, error)) return true;
    showError(parent, title, error);
    return false;
}

} // namespace openamk
