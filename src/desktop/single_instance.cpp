#include "desktop/single_instance.h"
#include <QElapsedTimer>
#include <QLockFile>
#include <QLocalSocket>
#include <QThread>
#include <algorithm>

namespace crossdesk::desktop {
InstanceStart claimOrForward(QLockFile& lock, const QString& name, const QByteArray& command, int timeoutMs) {
    QElapsedTimer elapsed; elapsed.start();
    do {
        if (lock.tryLock(0)) return InstanceStart::Acquired;
        QLocalSocket existing; existing.connectToServer(name);
        const int budget = std::max(1, std::min(100, timeoutMs - int(elapsed.elapsed())));
        if (existing.waitForConnected(budget) && existing.write(command) == command.size() &&
            (existing.bytesToWrite() == 0 || existing.waitForBytesWritten(1000))) return InstanceStart::Forwarded;
        if (elapsed.elapsed() >= timeoutMs) break;
        QThread::msleep(20);
    } while (true);
    return InstanceStart::Busy;
}
}
