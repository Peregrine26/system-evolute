#pragma once
#include <QByteArray>
#include <QString>
class QLockFile;
namespace crossdesk::desktop {
enum class InstanceStart { Acquired, Forwarded, Busy };
// Retry while the lock owner is still opening its local server. Only the owner
// of the lock may create/remove the server or access the workspace as primary.
InstanceStart claimOrForward(QLockFile& lock, const QString& name, const QByteArray& command, int timeoutMs = 4000);
}
