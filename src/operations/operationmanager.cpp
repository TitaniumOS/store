// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "operations/operationmanager.h"

#include "base/logging.h"

using namespace titanium::base;

namespace store {

static LogCategory& operationsLog()
{
    static LogCategory category("store-operations");
    return category;
}

OperationManager::OperationManager(Catalog* catalog, FlatpakWorker* flatpak)
    : m_catalog(catalog)
    , m_flatpak(flatpak)
{
}

size_t OperationManager::enqueue(Task task)
{
    // One operation per application at a time: a second request for the
    // same record replaces a queued one, and never duplicates a running
    // one.
    for (size_t i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks[i].recordId == task.recordId && m_tasks[i].state == Task::State::Queued
            && m_tasks[i].kind == task.kind) {
            m_tasks[i] = std::move(task);
            m_tasks[i].state = Task::State::Queued;
            changed.emit();
            runNext();
            return i;
        }
    }
    m_tasks.push_back(std::move(task));
    const size_t index = m_tasks.size() - 1;
    changed.emit();
    runNext();
    return index;
}

void OperationManager::cancel(size_t index)
{
    if (index >= m_tasks.size())
        return;
    Task& task = m_tasks[index];
    if (task.state == Task::State::Queued) {
        task.state = Task::State::Cancelled;
        task.status = "cancelled";
        taskChanged(index);
        taskFinished(index, false, "cancelled");
        return;
    }
    if (task.state != Task::State::Running)
        return;
    if (m_nativeRunning && &m_tasks[index] == &task) {
        if (m_native)
            m_native->cancel();
        return;
    }
    if (m_flatpakRunning && &m_tasks[index] == &task) {
        m_flatpak->cancel();
        return;
    }
}

bool OperationManager::isBusy(const std::string& recordId) const
{
    for (const Task& task : m_tasks) {
        if (task.recordId == recordId
            && (task.state == Task::State::Queued || task.state == Task::State::Running))
            return true;
    }
    return false;
}

void OperationManager::runNext()
{
    if (!m_nativeRunning) {
        for (size_t i = 0; i < m_tasks.size(); ++i) {
            if (m_tasks[i].state != Task::State::Queued)
                continue;
            switch (m_tasks[i].kind) {
            case Kind::InstallNative:
            case Kind::UpdateNative:
            case Kind::RemoveNative:
            case Kind::InstallLocalDeb:
                runNative(m_tasks[i]);
                return;
            default:
                break;
            }
        }
    }
    if (!m_flatpakRunning) {
        for (size_t i = 0; i < m_tasks.size(); ++i) {
            if (m_tasks[i].state != Task::State::Queued)
                continue;
            switch (m_tasks[i].kind) {
            case Kind::InstallFlatpak:
            case Kind::UpdateFlatpak:
            case Kind::RemoveFlatpak:
            case Kind::InstallFlatpakRef:
            case Kind::InstallFlatpakBundle:
                runFlatpak(m_tasks[i]);
                return;
            default:
                break;
            }
        }
    }
}

void OperationManager::runNative(Task& task)
{
    const size_t index = size_t(&task - m_tasks.data());
    m_nativeRunning = true;
    task.state = Task::State::Running;
    task.progress = -1;
    task.status = "preparing";
    taskChanged(index);

    m_native = std::make_unique<titanium::packagekit::Operation>();
    m_native->onChanged = [this, index] {
        if (index >= m_tasks.size() || !m_native)
            return;
        Task& running = m_tasks[index];
        switch (m_native->state()) {
        case titanium::packagekit::Operation::State::Preparing:
            running.status = "preparing";
            break;
        case titanium::packagekit::Operation::State::Downloading:
            running.status = "downloading";
            break;
        case titanium::packagekit::Operation::State::Committing:
            running.status = "installing";
            break;
        default:
            break;
        }
        running.progress = m_native->progress();
        taskChanged(index);
    };
    m_native->onFinished = [this, index](const titanium::packagekit::Operation::Result& result) {
        m_native.reset();
        m_nativeRunning = false;
        const bool success = result.success;
        const bool cancelled = result.cancelled;
        // The authorization the user dismissed is neither a failure nor a
        // completion: nothing was changed, by the user's own choice, so the
        // task ends as cancelled rather than claiming it was done.
        if (result.errorCode == titanium::packagekit::Transaction::kErrorNotAuthorized)
            taskFinished(index, false, "cancelled");
        else
            taskFinished(index, success || cancelled, result.error);
        // What is installed changed; the catalog follows its own answer.
        m_catalog->packageKit().load();
        runNext();
    };

    switch (task.kind) {
    case Kind::InstallNative:
        m_native->installPackages(task.ids);
        break;
    case Kind::UpdateNative:
        m_native->updatePackages(task.ids);
        break;
    case Kind::RemoveNative:
        // The dependencies a removal needs stay: the store's removal
        // dialog answered for them, and PackageKit refuses the rest.
        m_native->removePackages(task.ids, true, false);
        break;
    case Kind::InstallLocalDeb:
        // The one untrusted path: the user chose the file, the page warned
        // and they confirmed, and the daemon asks for its own authorization.
        m_native->installFiles({task.path}, false);
        break;
    default:
        break;
    }
}

void OperationManager::runFlatpak(Task& task)
{
    const size_t index = size_t(&task - m_tasks.data());
    m_flatpakRunning = true;
    task.state = Task::State::Running;
    task.progress = -1;
    task.status = "preparing";
    taskChanged(index);

    const auto onProgress = [this, index](const FlatpakProgress& progress) {
        if (index >= m_tasks.size())
            return;
        Task& running = m_tasks[index];
        running.status = progress.status.empty() ? "downloading" : progress.status;
        running.progress = progress.percent;
        taskChanged(index);
    };
    const auto done = [this, index](const std::string& error) {
        m_flatpakRunning = false;
        taskFinished(index, error.empty() || error == "cancelled", error == "cancelled" ? std::string() : error);
        // The installed Flatpaks and the launcher's entries follow.
        m_catalog->refreshInstalled();
        runNext();
    };

    switch (task.kind) {
    case Kind::InstallFlatpak: {
        // ids: the remote, then the ref.
        const std::string remote = task.ids.empty() ? std::string() : task.ids.front();
        std::vector<std::string> rest(task.ids.begin() + (task.ids.empty() ? 0 : 1), task.ids.end());
        const std::string ref = rest.empty() ? std::string() : rest.front();
        if (remote.empty() || ref.empty()) {
            m_flatpakRunning = false;
            taskFinished(index, false, "no source to install from");
            runNext();
            return;
        }
        m_flatpak->install(remote, ref, task.system, onProgress, done);
        break;
    }
    case Kind::UpdateFlatpak: {
        const std::string ref = task.ids.empty() ? std::string() : task.ids.front();
        if (ref.empty()) {
            m_flatpakRunning = false;
            taskFinished(index, false, "nothing to update");
            runNext();
            return;
        }
        m_flatpak->update(ref, task.system, onProgress, done);
        break;
    }
    case Kind::RemoveFlatpak: {
        const std::string ref = task.ids.empty() ? std::string() : task.ids.front();
        if (ref.empty()) {
            m_flatpakRunning = false;
            taskFinished(index, false, "nothing to remove");
            runNext();
            return;
        }
        m_flatpak->uninstall(ref, task.system, [this, index, done](const std::string& error) {
            done(error);
        });
        break;
    }
    case Kind::InstallFlatpakRef:
        m_flatpak->installRefFile(
                task.path, onProgress,
                [this, index, done](const std::string& error, const std::string&) { done(error); });
        break;
    case Kind::InstallFlatpakBundle:
        m_flatpak->installBundle(task.path, onProgress, done);
        break;
    default:
        break;
    }
}

void OperationManager::taskChanged(size_t index)
{
    changed.emit();
}

void OperationManager::taskFinished(size_t index, bool success, const std::string& error)
{
    if (index < m_tasks.size()) {
        Task& task = m_tasks[index];
        if (task.state == Task::State::Cancelled) {
            // Already reported.
        } else if (success && error.empty()) {
            task.state = Task::State::Done;
            task.progress = 100;
            task.status = "done";
        } else if (error == "cancelled") {
            task.state = Task::State::Cancelled;
            task.status = "cancelled";
        } else {
            task.state = Task::State::Failed;
            task.status = error.empty() ? "failed" : error;
            CF_WARNING(operationsLog()) << task.name << ": " << task.status;
        }
    }
    changed.emit();
    finished.emit(index);
    // The finished tasks stay listed until the page or the next run of the
    // store clears them; keep the list bounded.
    if (m_tasks.size() > 24) {
        size_t keep = 0;
        for (size_t i = 0; i < m_tasks.size(); ++i) {
            if (m_tasks[i].state == Task::State::Queued || m_tasks[i].state == Task::State::Running
                || m_tasks.size() - keep <= 24)
                m_tasks[keep++] = std::move(m_tasks[i]);
        }
        m_tasks.resize(keep);
        changed.emit();
    }
}

} // namespace store
