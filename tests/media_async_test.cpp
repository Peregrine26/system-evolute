#include "desktop/page_factories.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <iostream>
#include <memory>

using namespace crossdesk::desktop;
bool until(const std::function<bool()>& predicate) {
    QElapsedTimer elapsed; elapsed.start();
    while (!predicate() && elapsed.elapsed() < 5000) { QApplication::processEvents(); QThread::msleep(2); }
    return predicate();
}
int main(int argc, char** argv) {
    QApplication app(argc, argv); QTemporaryDir root; Store store(root.path());
    if (!store.load()) return 1;
    const auto id = store.addWidget("music", "fixture");
    auto readGate = std::make_shared<QSemaphore>(), commandGate = std::make_shared<QSemaphore>();
    std::atomic<int> reads{0}, commands{0}; std::atomic<bool> entered{false}, enteredB{false}, commandDone{false}, wrongThread{false}, wrongTarget{false};
    auto* guiThread = app.thread();
    MediaSessionBackend backend;
    backend.read = [&, readGate](const QString& selected, const QString&) {
        if (QThread::currentThread() == guiThread) wrongThread = true;
        const int call = ++reads;
        if (call == 1) { entered = true; readGate->tryAcquire(1, 3000); }
        if (selected == "B") { enteredB = true; if (call == 2) readGate->tryAcquire(1, 3000); }
        MediaSnapshot result; result.sessions = {{"A", "Player A"}, {"B", "Player B"}};
        result.source = selected.isEmpty() ? "A" : selected; result.title = "Track " + result.source;
        result.available = result.canToggle = true; return result;
    };
    backend.control = [&, commandGate](const QString& selected, const QString&, qint64, QString*) {
        if (QThread::currentThread() == guiThread) wrongThread = true; if (selected != "B") wrongTarget = true;
        ++commands; commandGate->tryAcquire(1, 3000); commandDone = true; return true;
    };
    int notices = 0, ticks = 0; QTimer heartbeat; heartbeat.setInterval(5);
    QObject::connect(&heartbeat, &QTimer::timeout, &app, [&] { ++ticks; }); heartbeat.start();
    std::unique_ptr<QWidget> page(createUtilityPage(store, id, [&](const QString&) { ++notices; }, backend));
    page->show(); bool ok = until([&] { return entered && ticks >= 3; });
    auto check = [&](bool value, const char* text) { if (!value) { ok = false; std::cerr << text << '\n'; } };
    check(ok, "slow media read blocked GUI events"); readGate->release();
    auto* selector = page->findChild<QComboBox*>("mediaSessions"); auto* metadata = page->findChild<QLabel*>("mediaMetadata");
    check(until([&] { return metadata->text().contains("Track A") && selector->findData("B") >= 0; }), "initial async read did not render");
    QPushButton* play = nullptr; for (auto* button : page->findChildren<QPushButton*>()) if (button->text() == QString::fromUtf8("播放")) play = button;
    if (!play) { readGate->release(3); commandGate->release(3); return 1; }
    selector->setCurrentIndex(selector->findData("B"));
    check(!play->isEnabled(), "changing sessions retained controls for the old player"); play->click();
    check(until([&] { return enteredB.load(); }) && commands == 0, "old player received a command during a session change");
    readGate->release(); check(until([&] { return metadata->text().contains("Track B") && play->isEnabled(); }), "new session did not become ready");
    play->click(); check(until([&] { return commands == 1; }), "command did not run asynchronously");
    QElapsedTimer destroying; destroying.start(); page.reset();
    check(destroying.elapsed() < 500, "closing a music page waited on an unresponsive player");
    commandGate->release(); readGate->release(3);
    check(until([&] { return commandDone.load(); }) && !wrongThread && !wrongTarget && notices == 0, "worker lifetime, thread or selected-player contract failed");
    return ok ? 0 : 1;
}
