// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"
#include "backends/flatpakworker.h"
#include "catalog/catalog.h"
#include "titanium/packagekit/operation.h"

namespace store {

// The operations the user asked for, run one native package operation and
// one Flatpak operation at a time -- each package system serializes its own
// work -- and reported together on the downloads page however the pages are
// navigated or the store is closed and opened again. Nothing runs as root:
// the native operations go through PackageKit and the session's polkit
// agent, the Flatpak ones through the Flatpak system helper's own
// authorization, which the same agent answers.
class OperationManager
{
public:
    OperationManager(Catalog* catalog, FlatpakWorker* flatpak);

    enum class Kind {
        InstallNative,
        UpdateNative,
        RemoveNative,
        // A local .deb the user was warned about and confirmed.
        InstallLocalDeb,
        InstallFlatpak,
        UpdateFlatpak,
        RemoveFlatpak,
        // A .flatpakref file's application.
        InstallFlatpakRef,
        // A .flatpak bundle file.
        InstallFlatpakBundle,
    };

    struct Task
    {
        Kind kind;
        // The catalog record the page showed, where one was.
        std::string recordId;
        std::string name;
        // What the row says under the name: the source, the version.
        std::string detail;
        // Native: the PackageKit package ids. Flatpak: the ref, with the
        // remote first for an installation. Local: the file paths.
        std::vector<std::string> ids;
        std::string path;
        // The Flatpak installation the ref belongs to.
        bool system = true;

        // Runtime state.
        enum class State {
            Queued,
            Running,
            Done,
            Failed,
            Cancelled,
        };
        State state = State::Queued;
        // While running and queued: 0 to 100, -1 unknown.
        int progress = -1;
        // Running, done or failed: what the operation is doing or how it
        // ended, in the backend's own words where it said them.
        std::string status;
    };

    // Adds the task to its lane's queue and returns the task's index, the
    // identity the pages follow it by.
    size_t enqueue(Task task);
    // Stops the running task of a record where it is still safe to stop;
    // a queued one is dropped. The task ends Cancelled.
    void cancel(size_t index);

    const std::vector<Task>& tasks() const { return m_tasks; }
    bool isBusy(const std::string& recordId) const;

    // Any task changed, on the loop's thread: state, progress or status.
    titanium::base::Signal<> changed;
    // One task ended; its index.
    titanium::base::Signal<size_t> finished;

private:
    void runNext();
    void runNative(Task& task);
    void runFlatpak(Task& task);
    void taskChanged(size_t index);
    void taskFinished(size_t index, bool success, const std::string& error);
    const char* kindName(Kind kind) const;

    Catalog* m_catalog;
    FlatpakWorker* m_flatpak;
    std::vector<Task> m_tasks;
    std::unique_ptr<titanium::packagekit::Operation> m_native;
    bool m_nativeRunning = false;
    bool m_flatpakRunning = false;
    bool m_recheckAfterNative = false;
};

} // namespace store
