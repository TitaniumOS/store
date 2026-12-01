// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "backends/flatpakworker.h"

#include <flatpak.h>
#include <glib.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#include "base/logging.h"

using namespace titanium::base;

namespace store {

static LogCategory& flatpakLog()
{
    static LogCategory category("store-flatpak");
    return category;
}

namespace {

// One .flatpakrepo or .flatpakref file's contents, for the APIs that take
// them as GBytes. The caller owns the bytes.
GBytes* fileBytes(const std::string& path, std::string* error)
{
    gchar* contents = nullptr;
    gsize length = 0;
    g_autoptr(GError) loadError = nullptr;
    if (!g_file_get_contents(path.c_str(), &contents, &length, &loadError)) {
        *error = loadError ? loadError->message : "cannot read the file";
        return nullptr;
    }
    return g_bytes_new_take(contents, length);
}

struct Operation
{
    // Set while the transaction runs, so cancel() can stop it.
    GCancellable* cancellable = nullptr;
};

} // namespace

// The GLib thread. Every Flatpak call happens on it, with its own main
// context pushed as the thread's default, so the transactions' signals
// dispatch while they run. Jobs are plain function objects posted to the
// context; the answers go back to the UI loop with its post(), which is
// safe from any thread.
class FlatpakWorker::Thread
{
public:
    explicit Thread(EventLoop* loop)
        : m_loop(loop)
        // The context is made before the thread starts, so its address is
        // fixed from construction: whatever posts a job wakes the very
        // context this thread iterates, even a job posted before the
        // thread first runs. A wakeup that arrives early is not lost --
        // GLib keeps it signalled, and the next blocking iteration
        // returns at once.
        , m_context(g_main_context_new())
    {
        m_thread = std::thread([this] { run(); });
    }

    ~Thread()
    {
        {
            std::lock_guard lock(m_mutex);
            m_quit = true;
        }
        g_main_context_wakeup(m_context);
        if (m_thread.joinable())
            m_thread.join();
        // The context was pushed and popped on the thread itself, in
        // run(); nothing uses it once that thread has ended.
        g_main_context_unref(m_context);
    }

    void post(std::function<void()> job)
    {
        {
            std::lock_guard lock(m_mutex);
            m_jobs.push_back(std::move(job));
        }
        g_main_context_wakeup(m_context);
    }

    void answer(std::function<void()> reply)
    {
        m_loop->post(std::move(reply));
    }

    void cancel()
    {
        std::lock_guard lock(m_mutex);
        if (m_operation && m_operation->cancellable)
            g_cancellable_cancel(m_operation->cancellable);
    }

    // The transaction of the operation that runs now, with its signals
    // answered and its progress passed on.
    void runTransaction(FlatpakInstallation* installation, FlatpakTransaction* transaction,
                        const std::function<void(FlatpakProgress)>& onProgress, std::string* error)
    {
        std::shared_ptr<Operation> operation = std::make_shared<Operation>();
        operation->cancellable = g_cancellable_new();
        {
            std::lock_guard lock(m_mutex);
            m_operation = operation;
        }

        g_signal_connect(transaction, "new-operation",
                         GCallback(+[](FlatpakTransaction*, FlatpakTransactionOperation*,
                                       FlatpakTransactionProgress* progress, gpointer data) {
                             auto* self = static_cast<Thread*>(data);
                             // The sink is taken under the lock and carried
                             // into the reply by value: the reply runs on
                             // the UI loop, where neither this thread's
                             // members nor this thread itself are safe to
                             // touch.
                             std::function<void(FlatpakProgress)> sink;
                             {
                                 std::lock_guard lock(self->m_mutex);
                                 sink = self->m_onProgress;
                             }
                             if (!sink)
                                 return;
                             FlatpakProgress report;
                             char* status = flatpak_transaction_progress_get_status(progress);
                             if (status) {
                                 report.status = status;
                                 g_free(status);
                             }
                             report.percent = flatpak_transaction_progress_get_progress(progress);
                             if (flatpak_transaction_progress_get_is_estimating(progress))
                                 report.percent = -1;
                             self->answer([sink = std::move(sink), report] { sink(report); });
                         }),
                         this);

        GError* runError = nullptr;
        const gboolean ok = flatpak_transaction_run(transaction, operation->cancellable, &runError);
        {
            std::lock_guard lock(m_mutex);
            m_operation.reset();
            m_onProgress = nullptr;
        }
        if (!ok) {
            // A cancellation of an operation that had begun is reported as
            // such; the caller decides what the user sees.
            if (g_error_matches(runError, G_IO_ERROR, G_IO_ERROR_CANCELLED))
                *error = "cancelled";
            else
                *error = runError ? runError->message : "the operation failed";
        }
        g_clear_error(&runError);
        g_object_unref(transaction);
        g_object_unref(installation);
    }

    void setProgressSink(std::function<void(FlatpakProgress)> sink)
    {
        std::lock_guard lock(m_mutex);
        m_onProgress = std::move(sink);
    }

private:
    void run()
    {
        // The thread's own default context, pushed and popped here, on
        // this thread: GLib's thread-default stack is per thread, so the
        // push of run() and the pop below must not happen anywhere else.
        g_main_context_push_thread_default(m_context);
        while (true) {
            {
                std::lock_guard lock(m_mutex);
                if (m_quit) {
                    if (m_jobs.empty())
                        break;
                }
            }
            while (g_main_context_pending(m_context)) {
                g_main_context_dispatch(m_context);
            }
            std::vector<std::function<void()>> jobs;
            {
                std::lock_guard lock(m_mutex);
                jobs.swap(m_jobs);
            }
            for (auto& job : jobs)
                job();
            if (!jobs.empty())
                continue;
            g_main_context_iteration(m_context, TRUE);
        }
        g_main_context_pop_thread_default(m_context);
    }

    EventLoop* m_loop;
    GMainContext* m_context = nullptr;
    std::thread m_thread;
    std::mutex m_mutex;
    std::vector<std::function<void()>> m_jobs;
    std::function<void(FlatpakProgress)> m_onProgress;
    std::shared_ptr<Operation> m_operation;
    bool m_quit = false;
};

namespace {

FlatpakInstallation* openInstallation(bool system, std::string* error)
{
    g_autoptr(GError) openError = nullptr;
    FlatpakInstallation* installation = system ? flatpak_installation_new_system(nullptr, &openError)
                                               : flatpak_installation_new_user(nullptr, &openError);
    // The error is optional: a caller that only wants to know whether an
    // installation exists passes none, and a machine without one -- a fresh
    // system, before anything installed a Flatpak -- must not crash it.
    if (!installation && error)
        *error = openError ? openError->message : "cannot reach the installation";
    return installation;
}

FlatpakRefData refData(FlatpakRef* ref, bool system)
{
    FlatpakRefData data;
    data.ref = flatpak_ref_format_ref(ref);
    data.name = flatpak_ref_get_name(ref);
    data.branch = flatpak_ref_get_branch(ref);
    data.arch = flatpak_ref_get_arch(ref);
    data.system = system;
    if (FLATPAK_IS_REMOTE_REF(ref)) {
        const char* origin = flatpak_remote_ref_get_remote_name(FLATPAK_REMOTE_REF(ref));
        if (origin)
            data.origin = origin;
    }
    return data;
}

} // namespace

FlatpakWorker::FlatpakWorker(EventLoop* loop)
    : m_thread(new Thread(loop))
{
}

FlatpakWorker::~FlatpakWorker()
{
    delete m_thread;
}

void FlatpakWorker::listInstalled(std::function<void(std::vector<FlatpakRefData>, Error)> done)
{
    m_thread->post([this, done] {
        std::vector<FlatpakRefData> refs;
        std::string error;
        for (const bool system : {false, true}) {
            FlatpakInstallation* installation = openInstallation(system, &error);
            if (!installation)
                continue; // A user installation that does not exist yet.
            g_autoptr(GError) listError = nullptr;
            GPtrArray* installed = flatpak_installation_list_installed_refs_by_kind(
                    installation, FLATPAK_REF_KIND_APP, nullptr, &listError);
            for (guint i = 0; installed && i < installed->len; ++i) {
                FlatpakInstalledRef* ref = FLATPAK_INSTALLED_REF(g_ptr_array_index(installed, i));
                FlatpakRefData data = refData(FLATPAK_REF(ref), system);
                const char* version = flatpak_installed_ref_get_appdata_version(ref);
                if (version && *version)
                    data.branch = data.branch + " (" + version + ")";
                refs.push_back(std::move(data));
            }
            if (installed)
                g_ptr_array_unref(installed);
            g_object_unref(installation);
        }
        m_thread->answer([done, refs, error] { done(refs, error); });
    });
}

void FlatpakWorker::listRemotes(std::function<void(std::vector<SoftwareSource>, Error)> done)
{
    m_thread->post([this, done] {
        std::vector<SoftwareSource> sources;
        std::string error;
        for (const bool system : {false, true}) {
            FlatpakInstallation* installation = openInstallation(system, &error);
            if (!installation)
                continue;
            g_autoptr(GError) listError = nullptr;
            GPtrArray* remotes = flatpak_installation_list_remotes(installation, nullptr, &listError);
            for (guint i = 0; remotes && i < remotes->len; ++i) {
                FlatpakRemote* remote = FLATPAK_REMOTE(g_ptr_array_index(remotes, i));
                SoftwareSource source;
                source.flatpak = true;
                source.system = system;
                const char* name = flatpak_remote_get_name(remote);
                source.id = (system ? "flatpak-system-" : "flatpak-user-") + std::string(name ? name : "");
                source.name = name ? name : "";
                source.enabled = !flatpak_remote_get_disabled(remote);
                char* title = flatpak_remote_get_title(remote);
                if (title && *title)
                    source.name = title;
                g_free(title);
                char* url = flatpak_remote_get_url(remote);
                if (url) {
                    source.detail = url;
                    g_free(url);
                }
                sources.push_back(std::move(source));
            }
            if (remotes)
                g_ptr_array_unref(remotes);
            g_object_unref(installation);
        }
        m_thread->answer([done, sources, error] { done(sources, error); });
    });
}

void FlatpakWorker::hasFlathub(std::function<void(bool present)> done)
{
    m_thread->post([this, done] {
        bool present = false;
        for (const bool system : {false, true}) {
            FlatpakInstallation* installation = openInstallation(system, nullptr);
            if (!installation)
                continue;
            g_autoptr(GError) listError = nullptr;
            GPtrArray* remotes = flatpak_installation_list_remotes(installation, nullptr, &listError);
            for (guint i = 0; !present && remotes && i < remotes->len; ++i) {
                FlatpakRemote* remote = FLATPAK_REMOTE(g_ptr_array_index(remotes, i));
                char* url = flatpak_remote_get_url(remote);
                if (url && strstr(url, "dl.flathub.org") != nullptr)
                    present = true;
                g_free(url);
            }
            if (remotes)
                g_ptr_array_unref(remotes);
            g_object_unref(installation);
        }
        m_thread->answer([done, present] { done(present); });
    });
}

void FlatpakWorker::listUpdates(std::function<void(std::vector<FlatpakRefData>, Error)> done)
{
    m_thread->post([this, done] {
        std::vector<FlatpakRefData> updates;
        std::string error;
        for (const bool system : {false, true}) {
            FlatpakInstallation* installation = openInstallation(system, &error);
            if (!installation)
                continue;
            g_autoptr(GError) listError = nullptr;
            GPtrArray* installed = flatpak_installation_list_installed_refs_by_kind(
                    installation, FLATPAK_REF_KIND_APP, nullptr, &listError);
            for (guint i = 0; installed && i < installed->len; ++i) {
                FlatpakInstalledRef* ref = FLATPAK_INSTALLED_REF(g_ptr_array_index(installed, i));
                const char* origin = flatpak_installed_ref_get_origin(ref);
                if (!origin || !*origin)
                    continue;
                g_autoptr(GError) fetchError = nullptr;
                FlatpakRemoteRef* remote = flatpak_installation_fetch_remote_ref_sync(
                        installation, origin, FLATPAK_REF_KIND_APP, flatpak_ref_get_name(FLATPAK_REF(ref)),
                        flatpak_ref_get_arch(FLATPAK_REF(ref)), flatpak_ref_get_branch(FLATPAK_REF(ref)),
                        nullptr, &fetchError);
                if (!remote)
                    continue; // Offline, or the remote no longer has it.
                const char* installedCommit = flatpak_ref_get_commit(FLATPAK_REF(ref));
                const char* remoteCommit = flatpak_ref_get_commit(FLATPAK_REF(remote));
                if (installedCommit && remoteCommit && strcmp(installedCommit, remoteCommit) != 0) {
                    FlatpakRefData data = refData(FLATPAK_REF(ref), system);
                    data.origin = origin;
                    updates.push_back(std::move(data));
                }
                g_object_unref(remote);
            }
            if (installed)
                g_ptr_array_unref(installed);
            g_object_unref(installation);
        }
        m_thread->answer([done, updates, error] { done(updates, error); });
    });
}

void FlatpakWorker::loadMetadata(const std::string& ref, bool system,
                                 std::function<void(std::vector<std::string>, Error)> done)
{
    m_thread->post([this, ref, system, done] {
        std::vector<std::string> permissions;
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, permissions, error] { done(permissions, error); });
            return;
        }
        // The ref is app/name/arch/branch.
        const std::string name = ref.substr(ref.find('/') + 1);
        const std::string withoutName = name.substr(name.find('/') + 1);
        const std::string arch = withoutName.substr(0, withoutName.find('/'));
        const std::string branch = withoutName.substr(withoutName.find('/') + 1);
        FlatpakInstalledRef* installed = flatpak_installation_get_installed_ref(
                installation, FLATPAK_REF_KIND_APP, name.c_str(), arch.c_str(), branch.c_str(), nullptr, nullptr);
        if (installed) {
            g_autoptr(GError) metadataError = nullptr;
            g_autoptr(GBytes) bytes = flatpak_installed_ref_load_metadata(installed, nullptr, &metadataError);
            if (bytes) {
                g_autoptr(GKeyFile) metadata = g_key_file_new();
                gsize length = 0;
                const gchar* data = static_cast<const gchar*>(g_bytes_get_data(bytes, &length));
                if (g_key_file_load_from_data(metadata, data, length, G_KEY_FILE_NONE, nullptr)) {
                    for (const char* group : {"Context", "Environment"}) {
                        gchar** keys = g_key_file_get_keys(metadata, group, nullptr, nullptr);
                        for (guint i = 0; keys && keys[i]; ++i) {
                            gchar* value = g_key_file_get_string(metadata, group, keys[i], nullptr);
                            std::string line = keys[i];
                            if (value && *value) {
                                line += "=";
                                line += value;
                            }
                            permissions.push_back(std::move(line));
                            g_free(value);
                        }
                        if (keys)
                            g_strfreev(keys);
                    }
                }
            }
            g_object_unref(installed);
        }
        g_object_unref(installation);
        m_thread->answer([done, permissions, error] { done(permissions, error); });
    });
}

void FlatpakWorker::install(const std::string& remote, const std::string& ref, bool system,
                            std::function<void(FlatpakProgress)> onProgress,
                            std::function<void(Error)> done)
{
    m_thread->post([this, remote, ref, system, onProgress, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) makeError = nullptr;
        FlatpakTransaction* transaction
                = flatpak_transaction_new_for_installation(installation, nullptr, &makeError);
        if (!transaction) {
            error = makeError ? makeError->message : "cannot start the installation";
            g_object_unref(installation);
            m_thread->answer([done, error] { done(error); });
            return;
        }
        // The session's polkit agent answers the system helper's ask.
        flatpak_transaction_set_no_interaction(transaction, FALSE);
        g_autoptr(GError) addError = nullptr;
        if (!flatpak_transaction_add_install(transaction, remote.c_str(), ref.c_str(), nullptr, &addError))
            error = addError ? addError->message : "the application is not known to that remote";
        if (error.empty()) {
            m_thread->setProgressSink(onProgress);
            m_thread->runTransaction(installation, transaction, onProgress, &error);
        } else {
            g_object_unref(transaction);
            g_object_unref(installation);
        }
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::installRefFile(const std::string& path,
                                   std::function<void(FlatpakProgress)> onProgress,
                                   std::function<void(Error, std::string installedRef)> done)
{
    m_thread->post([this, path, onProgress, done] {
        std::string error;
        std::string installedRef;
        std::string loadError;
        g_autoptr(GBytes) contents = fileBytes(path, &loadError);
        if (!contents) {
            m_thread->answer([done, loadError, installedRef] { done(loadError, installedRef); });
            return;
        }

        // The ref file names its remote and its ref; read them for the
        // transaction, which adds the remote itself when it is missing.
        FlatpakInstallation* installation = openInstallation(true, &error);
        if (!installation) {
            m_thread->answer([done, error, installedRef] { done(error, installedRef); });
            return;
        }
        g_autoptr(GError) makeError = nullptr;
        FlatpakTransaction* transaction
                = flatpak_transaction_new_for_installation(installation, nullptr, &makeError);
        if (!transaction) {
            error = makeError ? makeError->message : "cannot start the installation";
            g_object_unref(installation);
            m_thread->answer([done, error, installedRef] { done(error, installedRef); });
            return;
        }
        flatpak_transaction_set_no_interaction(transaction, FALSE);
        g_autoptr(GError) addError = nullptr;
        if (!flatpak_transaction_add_install_flatpakref(transaction, contents, &addError)) {
            error = addError ? addError->message : "the file does not describe an installable application";
            g_object_unref(transaction);
            g_object_unref(installation);
            m_thread->answer([done, error, installedRef] { done(error, installedRef); });
            return;
        }
        installedRef = "app/"; // Completed from the operation once it runs.
        m_thread->setProgressSink(onProgress);
        m_thread->runTransaction(installation, transaction, onProgress, &error);
        m_thread->answer([done, error, installedRef] { done(error, installedRef); });
    });
}

void FlatpakWorker::installBundle(const std::string& path,
                                  std::function<void(FlatpakProgress)> onProgress,
                                  std::function<void(Error)> done)
{
    m_thread->post([this, path, onProgress, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(true, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) makeError = nullptr;
        FlatpakTransaction* transaction
                = flatpak_transaction_new_for_installation(installation, nullptr, &makeError);
        if (!transaction) {
            error = makeError ? makeError->message : "cannot start the installation";
            g_object_unref(installation);
            m_thread->answer([done, error] { done(error); });
            return;
        }
        flatpak_transaction_set_no_interaction(transaction, FALSE);
        g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
        g_autoptr(GError) addError = nullptr;
        if (!flatpak_transaction_add_install_bundle(transaction, file, nullptr, &addError))
            error = addError ? addError->message : "the bundle cannot be installed";
        if (error.empty()) {
            m_thread->setProgressSink(onProgress);
            m_thread->runTransaction(installation, transaction, onProgress, &error);
        } else {
            g_object_unref(transaction);
            g_object_unref(installation);
        }
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::addRepoFile(const std::string& path, std::function<void(Error)> done)
{
    m_thread->post([this, path, done] {
        std::string error;
        std::string loadError;
        g_autoptr(GBytes) contents = fileBytes(path, &loadError);
        if (!contents) {
            m_thread->answer([done, loadError] { done(loadError); });
            return;
        }
        // The file names a remote; its name comes from its title, its
        // identity from the url and the key it is signed by. Add it to the
        // system installation only when it is not there already, so a
        // remote the user turned off stays off.
        g_autoptr(GError) parseError = nullptr;
        FlatpakRemote* remote = flatpak_remote_new_from_file("remote-from-file", contents, &parseError);
        if (!remote) {
            const std::string parsed = parseError ? parseError->message : "the file does not describe a remote";
            m_thread->answer([done, parsed] { done(parsed); });
            return;
        }
        const char* url = flatpak_remote_get_url(remote);
        if (!url || !*url) {
            m_thread->answer([done] { done("the file does not name the remote's address"); });
            return;
        }
        for (const bool system : {false, true}) {
            FlatpakInstallation* installation = openInstallation(system, &error);
            if (!installation)
                continue;
            g_autoptr(GError) listError = nullptr;
            GPtrArray* remotes = flatpak_installation_list_remotes(installation, nullptr, &listError);
            bool exists = false;
            for (guint i = 0; remotes && i < remotes->len; ++i) {
                FlatpakRemote* other = FLATPAK_REMOTE(g_ptr_array_index(remotes, i));
                char* otherUrl = flatpak_remote_get_url(other);
                if (otherUrl && strcmp(otherUrl, url) == 0)
                    exists = true;
                g_free(otherUrl);
            }
            if (remotes)
                g_ptr_array_unref(remotes);
            if (!exists) {
                g_autoptr(GError) addError = nullptr;
                if (!flatpak_installation_add_remote(installation, remote, TRUE, nullptr, &addError)) {
                    if (error.empty())
                        error = addError ? addError->message : "cannot add the remote";
                } else {
                    error.clear();
                    g_object_unref(installation);
                    m_thread->answer([done, error] { done(error); });
                    return;
                }
            } else {
                g_object_unref(installation);
                m_thread->answer([done, error] { done(error); });
                return;
            }
            g_object_unref(installation);
        }
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::update(const std::string& ref, bool system,
                           std::function<void(FlatpakProgress)> onProgress,
                           std::function<void(Error)> done)
{
    m_thread->post([this, ref, system, onProgress, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) makeError = nullptr;
        FlatpakTransaction* transaction
                = flatpak_transaction_new_for_installation(installation, nullptr, &makeError);
        if (!transaction) {
            error = makeError ? makeError->message : "cannot start the update";
            g_object_unref(installation);
            m_thread->answer([done, error] { done(error); });
            return;
        }
        flatpak_transaction_set_no_interaction(transaction, FALSE);
        g_autoptr(GError) addError = nullptr;
        if (!flatpak_transaction_add_update(transaction, ref.c_str(), nullptr, nullptr, &addError))
            error = addError ? addError->message : "the application cannot be updated from there";
        if (error.empty()) {
            m_thread->setProgressSink(onProgress);
            m_thread->runTransaction(installation, transaction, onProgress, &error);
        } else {
            g_object_unref(transaction);
            g_object_unref(installation);
        }
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::uninstall(const std::string& ref, bool system, std::function<void(Error)> done)
{
    m_thread->post([this, ref, system, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) makeError = nullptr;
        FlatpakTransaction* transaction
                = flatpak_transaction_new_for_installation(installation, nullptr, &makeError);
        if (!transaction) {
            error = makeError ? makeError->message : "cannot start the removal";
            g_object_unref(installation);
            m_thread->answer([done, error] { done(error); });
            return;
        }
        flatpak_transaction_set_no_interaction(transaction, FALSE);
        g_autoptr(GError) addError = nullptr;
        if (!flatpak_transaction_add_uninstall(transaction, ref.c_str(), &addError))
            error = addError ? addError->message : "that application is not installed";
        if (error.empty()) {
            m_thread->setProgressSink({});
            m_thread->runTransaction(installation, transaction, {}, &error);
        } else {
            g_object_unref(transaction);
            g_object_unref(installation);
        }
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::uninstallUnused(bool system, std::function<void(Error)> done)
{
    m_thread->post([this, system, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) pruneError = nullptr;
        if (!flatpak_installation_prune_local_repo(installation, nullptr, &pruneError))
            CF_WARNING(flatpakLog()) << "prune: " << (pruneError ? pruneError->message : "?");
        g_object_unref(installation);
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::setRemoteEnabled(const std::string& remote, bool system, bool enabled,
                                     std::function<void(Error)> done)
{
    m_thread->post([this, remote, system, enabled, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) getError = nullptr;
        FlatpakRemote* found = flatpak_installation_get_remote_by_name(installation, remote.c_str(), nullptr, &getError);
        if (!found) {
            error = getError ? getError->message : "no such remote";
            g_object_unref(installation);
            m_thread->answer([done, error] { done(error); });
            return;
        }
        flatpak_remote_set_disabled(found, !enabled);
        g_autoptr(GError) setError = nullptr;
        if (!flatpak_installation_modify_remote(installation, found, nullptr, &setError))
            error = setError ? setError->message : "cannot change the remote";
        g_object_unref(found);
        g_object_unref(installation);
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::refreshAppstream(bool system, std::function<void(Error)> done)
{
    m_thread->post([this, system, done] {
        std::string error;
        FlatpakInstallation* installation = openInstallation(system, &error);
        if (!installation) {
            m_thread->answer([done, error] { done(error); });
            return;
        }
        g_autoptr(GError) getError = nullptr;
        GPtrArray* remotes = flatpak_installation_list_remotes(installation, nullptr, &getError);
        for (guint i = 0; remotes && i < remotes->len; ++i) {
            FlatpakRemote* remote = FLATPAK_REMOTE(g_ptr_array_index(remotes, i));
            if (flatpak_remote_get_disabled(remote))
                continue;
            g_autoptr(GError) updateError = nullptr;
            if (!flatpak_installation_update_remote_sync(installation, flatpak_remote_get_name(remote),
                                                         nullptr, &updateError)) {
                CF_WARNING(flatpakLog()) << "remote metadata update: "
                                         << (updateError ? updateError->message : "?");
            }
        }
        if (remotes)
            g_ptr_array_unref(remotes);
        g_object_unref(installation);
        m_thread->answer([done, error] { done(error); });
    });
}

void FlatpakWorker::cancel()
{
    m_thread->cancel();
}

} // namespace store
