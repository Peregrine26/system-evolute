#include "desktop/single_instance.h"
#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <iostream>

using namespace crossdesk::desktop;
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv); const auto args = app.arguments();
    if (args.size() > 3 && args[1] == "--server") {
        QLockFile lock(args[2] + "/session.lock"); if (!lock.tryLock(0)) return 1;
        std::cout << "locked\n" << std::flush;
        if (args.contains("--lock-only")) { QThread::msleep(5000); return 0; }
        QThread::msleep(350); QLocalServer server; bool received = false;
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!server.listen(args[3])) return 1;
        QObject::connect(&server, &QLocalServer::newConnection, &app, [&] {
            auto* socket = server.nextPendingConnection();
            const auto read = [&, socket] { if (socket->canReadLine()) { received = socket->readLine() == "tools\n"; app.quit(); } };
            QObject::connect(socket, &QLocalSocket::readyRead, &app, read); read();
        });
        QTimer::singleShot(5000, &app, &QCoreApplication::quit); app.exec(); return received ? 0 : 1;
    }
    QTemporaryDir root; const auto name = "CrossDesk-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QProcess owner; owner.start(app.applicationFilePath(), {"--server", root.path(), name});
    if (!owner.waitForStarted(2000) || !owner.waitForReadyRead(2000)) return 1;
    QLockFile lock(root.path() + "/session.lock"); lock.setStaleLockTime(0);
    bool ok = claimOrForward(lock, name, "tools\n", 2000) == InstanceStart::Forwarded;
    ok &= owner.waitForFinished(2500) && owner.exitCode() == 0;
    if (owner.state() != QProcess::NotRunning) { owner.kill(); owner.waitForFinished(2000); }
    ok &= claimOrForward(lock, name, "show\n", 100) == InstanceStart::Acquired; lock.unlock();
    owner.start(app.applicationFilePath(), {"--server", root.path(), name, "--lock-only"});
    if (!owner.waitForStarted(2000) || !owner.waitForReadyRead(2000)) return 1;
    ok &= claimOrForward(lock, name, "show\n", 100) == InstanceStart::Busy;
    owner.kill(); owner.waitForFinished(2000);
    if (!ok) std::cerr << "Delayed startup forwarding, lock recovery or bounded timeout failed\n";
    return ok ? 0 : 1;
}
