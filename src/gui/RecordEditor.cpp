#include "gui/RecordEditor.hpp"
#include "gui/Icons.hpp"
#include "core/Localization.hpp"
#include "core/RecordText.hpp"
#include "core/ScriptIO.hpp"
#include "core/Tools.hpp"
#include <QAbstractTableModel>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QTableView>
#include <QTemporaryDir>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

namespace openamk {
namespace {
class Rows : public QAbstractTableModel {
public:
    QStringList lines;
    int rowCount(const QModelIndex& = {}) const override { return int(lines.size()); }
    int columnCount(const QModelIndex& = {}) const override { return 3; }
    QVariant headerData(int i, Qt::Orientation orientation, int role) const override {
        if (role != Qt::DisplayRole || orientation != Qt::Horizontal) return {};
        return QStringList{T("Index","№","Nr."), T("Event","Событие","Ereignis"),
                           T("Input","Значение","Eingabe")}.value(i);
    }
    QVariant data(const QModelIndex& idx, int role) const override {
        if (!idx.isValid()) return {};
        const auto& line = lines.at(idx.row());
        if (role == Qt::ForegroundRole) {
            const auto pal = themePalette();
            if (line.startsWith("Delay")) return pal.eventDelay;
            if (line.startsWith("Mouse Position")) return pal.eventMouseMove;
            if (line.startsWith("Keyboard")) return pal.eventKeyboard;
            return pal.eventMouseClick;
        }
        if (role != Qt::DisplayRole) return {};
        if (!idx.column()) return idx.row()+1;
        if (idx.column()==2) return line.section(" : ",1);
        const auto kind = line.section(" : ",0,0);
        if (kind=="Delay") return T("Delay","Задержка","Verzögerung");
        if (kind=="Mouse Position") return T("Mouse Position","Позиция мыши","Mausposition");
        if (kind=="Mouse Event") return T("Mouse Event","Кнопка мыши","Maustaste");
        if (kind=="Mouse Wheel") return T("Mouse Wheel","Колесо","Mausrad");
        return T("Keyboard Event","Клавиша","Tastatur");
    }
    void reset(QStringList next) {
        beginResetModel();
        lines = std::move(next);
        endResetModel();
    }
};
}

bool editEvents(QWidget* parent, QVector<RecordedEvent>& events) {
    QDialog d(parent, Qt::Dialog | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    d.setWindowTitle(T("Edit Record","Редактор записи","Aufnahme bearbeiten"));
    d.resize(790,545);
    auto* layout = new QVBoxLayout(&d);
    auto* toolbar = new QToolBar(&d);
    auto* view = new QTableView(&d);
    Rows model;
    model.lines = record::lines(events);
    view->setModel(&model);
    view->verticalHeader()->hide();
    view->verticalHeader()->setDefaultSectionSize(26);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::ContiguousSelection);
    view->setShowGrid(false);
    view->horizontalHeader()->setStretchLastSection(true);
    view->setColumnWidth(1,220);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    layout->addWidget(toolbar);
    layout->addWidget(view);
    layout->addWidget(buttons);
    auto error = [&](const QString& text){ QMessageBox::warning(&d,d.windowTitle(),text); };
    auto parse = [&](QVector<RecordedEvent>& parsed) {
        int line = 0;
        if (record::parse(model.lines,parsed,line)) return true;
        if (line > 0) view->selectRow(line-1);
        error(T("Check line %1. Use a position before clicking and an event after each delay.",
                "Проверьте строку %1. Перед кликом нужна позиция, после задержки — событие.",
                "Zeile %1 prüfen. Position vor einem Klick und Ereignis nach jeder Pause erforderlich.").arg(line));
        return false;
    };
    auto edit = [&](bool insert) {
        int i = view->currentIndex().row();
        if (i < 0 && !insert) return;
        bool ok;
        auto raw = QInputDialog::getText(&d, d.windowTitle(),
            "Mouse Position : X:798 Y:407\nDelay : 6 ms\nMouse Event : Left Down / Left Up\nKeyboard Event : A Down / A Up",
            QLineEdit::Normal,insert ? "Delay : 100 ms" : model.lines[i], &ok);
        if (!ok) return;
        auto next = model.lines;
        if (insert) {
            if (i < 0) i = int(next.size());
            next.insert(i,raw.trimmed());
        } else next[i] = raw.trimmed();
        model.reset(std::move(next));
        view->selectRow(i);
    };
    auto move = [&](int dir) {
        auto selection = view->selectionModel()->selectedRows();
        if (selection.empty()) return;
        std::sort(selection.begin(),selection.end());
        int lo = selection.first().row(), hi = selection.last().row();
        auto next = model.lines;
        if (dir == 0) next.remove(lo,hi-lo+1);
        else if (dir < 0 && lo > 0) next.move(lo-1,hi);
        else if (dir > 0 && hi+1 < next.size()) next.move(hi+1,lo);
        else return;
        model.reset(std::move(next));
        if (!dir) { if (model.rowCount()) view->selectRow(qMin(lo, model.rowCount()-1)); return; }
        view->setCurrentIndex(model.index(lo+dir,0));
        view->selectionModel()->select(QItemSelection(model.index(lo+dir,0),model.index(hi+dir,2)),
                                         QItemSelectionModel::ClearAndSelect);
    };
    auto add = [&](Icon icon, const QString& text, auto fn) {
        auto* a = toolbar->addAction(iconFor(icon), text);
        QObject::connect(a, &QAction::triggered, &d, fn);
        return a;
    };
    add(Icon::Edit,L("dlg.action.title"),[&]{edit(false);});
    add(Icon::Add,L("dlg.common.add"),[&]{edit(true);});
    add(Icon::Down,L("edit.move_down"),[&]{move(1);});
    add(Icon::Up,L("edit.move_up"),[&]{move(-1);});
    add(Icon::Remove,L("edit.delete"),[&]{move(0);})->setShortcut(QKeySequence::Delete);
    QObject::connect(view,&QTableView::doubleClicked,&d,[&]{edit(false);});
    auto* opt = new QPushButton(T("Optimize","Оптимизировать","Optimieren"));
    toolbar->addWidget(opt);
    QObject::connect(opt,&QPushButton::clicked,&d,[&]{
        QVector<RecordedEvent> parsed;
        if (!parse(parsed)) return;
        auto cfg = AppSettingsStore::load().record;
        model.reset(record::lines(TrajectoryOptimizer::optimize(parsed,cfg.optimizeDistancePx,
                                      cfg.optimizeMinDelayMs,cfg.mergeConsecutiveMoves)));
    });
    auto* external = buttons->addButton(T("Edit Record in Notepad","Изменить в текстовом редакторе",
                                          "Im Texteditor bearbeiten"), QDialogButtonBox::ActionRole);
    QObject::connect(external, &QPushButton::clicked, &d, [&] {
        QVector<RecordedEvent> parsed;
        if (!parse(parsed)) return;
        QTemporaryDir temp;
        const QString path = temp.filePath("Record.txt");
        QString reason;
        if (!temp.isValid() || !record::write(path, parsed, reason) ||
            !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
            error(reason.isEmpty() ? T("Cannot open text editor","Редактор недоступен","Editor nicht verfügbar") : reason);
            return;
        }
        while (QMessageBox::information(&d, d.windowTitle(),
               T("Save the file in the editor, then press OK to reload it.",
                 "Сохраните файл в редакторе, затем нажмите ОК для загрузки правок.",
                 "Datei speichern und mit OK neu laden.")+"\n"+path,
               QMessageBox::Ok|QMessageBox::Cancel) == QMessageBox::Ok) {
            if (record::read(path,parsed,reason)) { model.reset(record::lines(parsed)); break; }
            error(reason);
        }
    });
    QObject::connect(buttons,&QDialogButtonBox::accepted,&d,[&]{if(parse(events)) d.accept();});
    QObject::connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    return d.exec()==QDialog::Accepted;
}
}
