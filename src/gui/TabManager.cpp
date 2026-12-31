#include "gui/MainWindow.hpp"
#include "core/Localization.hpp"
#include <QDir>
#include <QFileInfo>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTableWidget>

namespace openamk {

namespace {
QString canonicalOrAbsolutePath(const QString& path) {
    const QFileInfo fi(path);
    const QString canon = fi.canonicalFilePath();
    return canon.isEmpty() ? fi.absoluteFilePath() : canon;
}
} // namespace

bool sameScriptFilePath(const QString& a, const QString& b) {
    if (a.isEmpty() || b.isEmpty()) return false;
#if defined(Q_OS_WIN)
    return canonicalOrAbsolutePath(a).compare(canonicalOrAbsolutePath(b), Qt::CaseInsensitive) == 0;
#else
    return canonicalOrAbsolutePath(a) == canonicalOrAbsolutePath(b);
#endif
}

void MainWindow::saveCurrentTabState() {
    if (tabs.isEmpty()) tabs.append(TabDocument{});
    activeTab = qBound(0, activeTab, int(tabs.size()) - 1);
    auto& doc = tabs[activeTab];
    doc.script = script;
    doc.history = history;
    doc.filename = filename;
    doc.saved = saved;
    doc.dirty = dirty;
    doc.collapsed = collapsed;
    doc.currentRow = table ? table->currentRow() : -1;
}

void MainWindow::loadTabState(int index) {
    if (index < 0 || index >= tabs.size()) return;
    activeTab = index;
    const auto& doc = tabs.at(index);
    const int restoreRow = doc.currentRow;
    script = doc.script;
    history = doc.history;
    filename = doc.filename;
    saved = doc.saved;
    dirty = doc.dirty;
    collapsed = doc.collapsed;
    applyPlayOptionsToUi(script.hasPlayOptions ? script.playOptions : PlayOptions{});
    refresh(restoreRow >= 0 ? restoreRow : (script.actions.isEmpty() ? -1 : 0));
}

void MainWindow::updateTabBar() {
    if (!tabBar) return;
    if (tabs.isEmpty()) tabs.append(TabDocument{});
    activeTab = qBound(0, activeTab, int(tabs.size()) - 1);
    QSignalBlocker block(tabBar);
    while (tabBar->count() > tabs.size()) tabBar->removeTab(tabBar->count() - 1);
    while (tabBar->count() < tabs.size()) tabBar->addTab(QString());
    for (int i = 0; i < tabs.size(); ++i) {
        const bool isCur = (i == activeTab);
        const QString& tabFile = isCur ? filename : tabs.at(i).filename;
        const QString& tabName = isCur ? script.name : tabs.at(i).script.name;
        const bool tabDirty = isCur ? dirty : tabs.at(i).dirty;
        const QString base = tabFile.isEmpty()
            ? (tabName.isEmpty() || tabName == QLatin1String("Untitled") ? L("app.untitled") : tabName)
            : QFileInfo(tabFile).fileName();
        tabBar->setTabText(i, (tabDirty ? QStringLiteral("* ") : QString()) + base);
        tabBar->setTabToolTip(i, tabFile.isEmpty() ? base : QDir::toNativeSeparators(tabFile));
    }
    tabBar->setCurrentIndex(activeTab);
}

void MainWindow::newTab() {
    if (busy()) return;
    saveCurrentTabState();
    TabDocument fresh;
    fresh.script.name = L("app.untitled");
    fresh.history.clear(fresh.script);
    fresh.saved = ScriptIO::serializeToJson(fresh.script);
    tabs.append(std::move(fresh));
    loadTabState(int(tabs.size()) - 1);
}

void MainWindow::closeTab(int index) {
    if (busy() || index < 0 || index >= tabs.size()) return;
    saveCurrentTabState();
    if (tabs.size() == 1) {
        if (!canReplace()) return;
        resetDocument({}, {});
        return;
    }
    const int prevActive = activeTab;
    if (index != prevActive) {
        if (tabs.at(index).dirty) {
            loadTabState(index);
            if (!canReplace()) {
                loadTabState(prevActive);
                return;
            }
            tabs.removeAt(index);
            const int restored = (index < prevActive) ? (prevActive - 1) : prevActive;
            loadTabState(qBound(0, restored, int(tabs.size()) - 1));
        } else {
            tabs.removeAt(index);
            if (index < activeTab) --activeTab;
            updateTabBar();
        }
        return;
    }
    if (!canReplace()) return;
    tabs.removeAt(index);
    const int nextIdx = qBound(0, index, int(tabs.size()) - 1);
    loadTabState(nextIdx);
}

bool MainWindow::confirmCloseAllTabs() {
    saveCurrentTabState();
    for (int i = 0; i < tabs.size(); ++i) {
        if (!tabs.at(i).dirty) continue;
        if (i != activeTab) loadTabState(i);
        if (!canReplace()) return false;
        saveCurrentTabState();
    }
    return true;
}

} // namespace openamk
