// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/catalog.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "base/application_registry.h"
#include "base/json.h"
#include "base/strings.h"

using namespace titanium::base;

namespace store {
namespace {

// Case-insensitive containment over ASCII, as the search compares.
bool contains(const std::string& text, const std::string& term)
{
    if (term.empty())
        return true;
    if (text.size() < term.size())
        return false;
    const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    return std::search(text.begin(), text.end(), term.begin(), term.end(),
                       [&lower](char a, char b) { return lower(a) == lower(b); })
            != text.end();
}

bool startsWith(const std::string& text, const std::string& term)
{
    if (text.size() < term.size())
        return false;
    const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    for (size_t i = 0; i < term.size(); ++i)
        if (lower(text[i]) != lower(term[i]))
            return false;
    return true;
}

// The name part of a ref: app/org.example.App/x86_64/stable.
std::string refName(const std::string& ref)
{
    const size_t first = ref.find('/');
    if (first == std::string::npos)
        return {};
    const size_t second = ref.find('/', first + 1);
    if (second == std::string::npos)
        return ref.substr(first + 1);
    return ref.substr(first + 1, second - first - 1);
}

bool byName(const AppRecord& a, const AppRecord& b)
{
    return strings::compare(a.name, b.name) < 0;
}

} // namespace

Catalog::Catalog(EventLoop* loop, titanium::base::dbus::Connection* systemBus, FlatpakWorker* flatpak)
    : m_appStream(loop)
    , m_packageKit(systemBus)
    , m_flatpak(flatpak)
{
    m_subscriptions.push_back(m_appStream.ready.connect([this] {
        m_appStreamReady = true;
        rebuild();
    }));
    m_subscriptions.push_back(m_packageKit.changed.connect([this] {
        m_installedReady = !m_packageKit.installed().empty() || m_installedReady;
        rebuild();
    }));
    // The applications that appear and disappear as the desktop sees them,
    // Flatpak exports included.
    m_subscriptions.push_back(
            ApplicationRegistry::instance().changed.connect([this] { refreshInstalled(); }));

    m_flatpak->listInstalled([this](const std::vector<FlatpakRefData>& installed, const std::string&) {
        m_flatpakInstalled = installed;
        rebuild();
    });
    m_flatpak->listRemotes([this](const std::vector<SoftwareSource>& sources, const std::string&) {
        m_flatpakSources = sources;
        loadSources();
        sourcesChanged.emit();
    });
    loadFeatured();
}

void Catalog::start()
{
    m_appStream.load();
    m_packageKit.load();
    loadSources();
    refreshInstalled();
    m_flatpak->listInstalled([this](const std::vector<FlatpakRefData>& installed, const std::string&) {
        m_flatpakInstalled = installed;
        rebuild();
    });
    m_flatpak->listRemotes([this](const std::vector<SoftwareSource>& sources, const std::string&) {
        m_flatpakSources = sources;
        loadSources();
        sourcesChanged.emit();
    });
}

void Catalog::checkFlatpakUpdates()
{
    m_flatpakUpdatesKnown = false;
    m_flatpak->listUpdates([this](const std::vector<FlatpakRefData>& updates, const std::string&) {
        m_flatpakUpdates = updates;
        m_flatpakUpdatesKnown = true;
        rebuild();
    });
}

void Catalog::refreshInstalled()
{
    // The registry reads on its own thread and answers on this loop; the
    // installed desktop entries are whatever shows in the launcher.
    ApplicationRegistry& registry = ApplicationRegistry::instance();
    m_desktopApplications.clear();
    for (const std::shared_ptr<const DesktopEntry>& entry : registry.applications()) {
        DesktopApplication application;
        application.id = entry->id;
        application.name = entry->name;
        application.icon = entry->icon;
        m_desktopApplications.push_back(std::move(application));
    }
    // The Flatpak side re-answers through the worker's callback; the
    // native side through the PackageKit state.
    m_flatpak->listInstalled([this](const std::vector<FlatpakRefData>& installed, const std::string&) {
        m_flatpakInstalled = installed;
        rebuild();
    });
    rebuild();
}

const AppRecord* Catalog::byId(const std::string& id) const
{
    const auto found = m_byId.find(id);
    return found == m_byId.end() ? nullptr : &m_records[found->second];
}

std::vector<const AppRecord*> Catalog::featured() const
{
    // The curated list is a small file shipped with the store; only what
    // the catalog actually carries is shown, in its order.
    std::vector<const AppRecord*> result;
    for (const std::string& id : m_featured) {
        if (const AppRecord* record = byId(id))
            result.push_back(record);
    }
    return result;
}

std::vector<const AppRecord*> Catalog::ofCategory(const std::string& category) const
{
    std::vector<const AppRecord*> result;
    for (const AppRecord& record : m_records) {
        for (const std::string& candidate : record.categories) {
            if (candidate == category) {
                result.push_back(&record);
                break;
            }
        }
    }
    return result;
}

std::vector<const AppRecord*> Catalog::installedApplications() const
{
    std::vector<const AppRecord*> result;
    for (const AppRecord& record : m_records) {
        if (record.installed())
            result.push_back(&record);
    }
    // Applications no catalog record carries: local ones the desktop knows.
    m_localRecords.clear();
    for (const DesktopApplication& application : m_desktopApplications) {
        if (byId(application.id))
            continue;
        AppRecord record;
        record.id = application.id;
        record.desktopId = application.id;
        record.name = application.name;
        record.icon = application.icon;
        record.nativeInstalled = true; // A desktop entry of the system's own.
        m_localRecords.push_back(std::move(record));
        result.push_back(&m_localRecords.back());
    }
    std::sort(result.begin(), result.end(), [](const AppRecord* a, const AppRecord* b) {
        return strings::compare(a->name, b->name) < 0;
    });
    return result;
}

std::vector<const AppRecord*> Catalog::search(const std::string& terms) const
{
    // Every term must match; where the first one matches decides the rank,
    // and the name settles equal ranks. No invented popularity.
    std::vector<std::string> split;
    std::string term;
    std::istringstream stream(terms);
    while (std::getline(stream, term, ' ')) {
        while (!term.empty() && term.back() == ' ')
            term.pop_back();
        if (!term.empty())
            split.push_back(term);
    }
    if (split.empty())
        return {};

    struct Ranked
    {
        const AppRecord* record;
        int rank;
    };
    std::vector<Ranked> ranked;
    for (const AppRecord& record : m_records) {
        int rank = -1;
        bool every = true;
        for (const std::string& one : split) {
            if (startsWith(record.name, one))
                rank = std::max(rank, 0);
            else if (contains(record.name, one))
                rank = std::max(rank, 1);
            else if (contains(record.summary, one))
                rank = std::max(rank, 2);
            else if (std::any_of(record.keywords.begin(), record.keywords.end(),
                                 [&one](const std::string& keyword) { return contains(keyword, one); }))
                rank = std::max(rank, 3);
            else if (contains(record.description, one))
                rank = std::max(rank, 4);
            else if (contains(record.id, one))
                rank = std::max(rank, 5);
            else {
                every = false;
                break;
            }
        }
        if (every)
            ranked.push_back({&record, rank});
    }
    std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
        if (a.rank != b.rank)
            return a.rank < b.rank;
        return strings::compare(a.record->name, b.record->name) < 0;
    });
    std::vector<const AppRecord*> result;
    result.reserve(ranked.size());
    for (const Ranked& entry : ranked)
        result.push_back(entry.record);
    return result;
}

std::vector<Catalog::Update> Catalog::updates() const
{
    std::vector<Update> result;
    for (const auto& [packageName, newVersion] : m_packageKit.updatable()) {
        Update update;
        update.packageName = packageName;
        update.newVersion = newVersion;
        update.currentVersion = m_packageKit.installed().count(packageName)
                ? m_packageKit.installed().at(packageName) : std::string();
        // The record, where the catalog carries the package; its name and
        // id stand in where it does not.
        const AppRecord* record = nullptr;
        for (const AppRecord& candidate : m_records) {
            if (candidate.native && candidate.native->packageName == packageName) {
                record = &candidate;
                break;
            }
        }
        if (record) {
            update.recordId = record->id;
            update.name = record->name;
        } else {
            update.recordId = packageName;
            update.name = packageName;
        }
        result.push_back(std::move(update));
    }

    // The Flatpaks whose remote carries a newer build of the installed
    // ref, once the check answered.
    for (const FlatpakRefData& flatpak : m_flatpakUpdates) {
        Update update;
        update.flatpak = true;
        update.flatpakRef = flatpak.ref;
        update.newVersion = flatpak.branch;
        const std::string name = refName(flatpak.ref);
        const AppRecord* record = byId(name);
        if (record) {
            update.recordId = record->id;
            update.name = record->name;
        } else {
            update.recordId = name.empty() ? flatpak.ref : name;
            update.name = flatpak.name.empty() ? update.recordId : flatpak.name;
        }
        update.currentVersion = flatpak.branch;
        result.push_back(std::move(update));
    }
    return result;
}

void Catalog::rebuild()
{
    m_records.clear();
    m_byId.clear();

    // One record per AppStream component; the packages and the Flatpak
    // availability join it where the identities say they belong.
    for (const AppStreamComponent& component : m_appStream.components()) {
        AppRecord record;
        record.id = component.id;
        record.name = component.name;
        record.summary = component.summary;
        record.description = component.description;
        record.developer = component.developer;
        record.license = component.license;
        record.homepage = component.homepage;
        record.icon = component.icon;
        record.screenshots = component.screenshots;
        record.categories = component.categories;
        record.keywords = component.keywords;
        // The .desktop id of a desktop application is its component id.
        record.desktopId = component.id;

        for (const std::string& packageName : component.pkgnames) {
            if (m_packageKit.isInstalled(packageName)) {
                record.nativeInstalled = true;
                if (m_packageKit.updatable().count(packageName))
                    record.nativeUpdate = true;
                if (!record.installedVersion.empty())
                    continue;
                const auto installed = m_packageKit.installed().find(packageName);
                if (installed != m_packageKit.installed().end())
                    record.installedVersion = installed->second;
            }
            AppRecord::Native native;
            native.packageName = packageName;
            if (m_packageKit.updatable().count(packageName))
                native.version = m_packageKit.updatable().at(packageName);
            else if (m_packageKit.installed().count(packageName))
                native.version = m_packageKit.installed().at(packageName);
            record.native = std::move(native);
        }

        for (const std::string& flatpakRef : component.flatpakRefs) {
            AppRecord::Flatpak flatpak;
            flatpak.ref = flatpakRef;
            const size_t last = flatpakRef.rfind('/');
            flatpak.branch = last == std::string::npos ? std::string() : flatpakRef.substr(last + 1);
            record.flatpaks.push_back(std::move(flatpak));
        }

        m_records.push_back(std::move(record));
    }

    // The installed Flatpaks join the records by ref, and say what is
    // installed where the catalog had no idea.
    for (const FlatpakRefData& installed : m_flatpakInstalled) {
        const std::string name = refName(installed.ref);
        AppRecord* record = nullptr;
        for (AppRecord& candidate : m_records) {
            bool match = candidate.id == name;
            if (!match) {
                for (const AppRecord::Flatpak& flatpak : candidate.flatpaks) {
                    if (flatpak.ref == installed.ref) {
                        match = true;
                        break;
                    }
                }
            }
            if (match) {
                record = &candidate;
                break;
            }
        }
        if (record) {
            record->installedFlatpakRef = installed.ref;
            record->installedFlatpakSystem = installed.system;
            record->installedFlatpakBranch = installed.branch;
        } else {
            AppRecord fresh;
            fresh.id = name;
            fresh.name = installed.name;
            fresh.desktopId = name;
            fresh.installedFlatpakRef = installed.ref;
            fresh.installedFlatpakSystem = installed.system;
            fresh.installedFlatpakBranch = installed.branch;
            m_records.push_back(std::move(fresh));
        }
    }

    // The Flatpak updates, once their check answered, mark their records.
    for (const FlatpakRefData& update : m_flatpakUpdates) {
        const std::string name = refName(update.ref);
        for (AppRecord& candidate : m_records) {
            if (candidate.id != name && candidate.installedFlatpakRef != update.ref)
                continue;
            candidate.flatpakUpdate = true;
            break;
        }
    }

    std::sort(m_records.begin(), m_records.end(), byName);
    for (size_t i = 0; i < m_records.size(); ++i)
        m_byId[m_records[i].id] = i;

    m_state = m_appStreamReady && !m_records.empty() ? State::Ready
              : m_appStreamReady ? State::Empty
                                 : State::Loading;
    changed.emit();
}

void Catalog::loadFeatured()
{
    // A small file shipped with the store, its entries shown only when the
    // catalog really carries them.
    std::ifstream file(TITANIUM_STORE_FEATURED, std::ios::binary);
    if (!file)
        return;
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::optional<json::Value> parsed = json::Value::parse(buffer.str());
    if (!parsed || !parsed->isArray())
        return;
    for (const json::Value& entry : parsed->toArray()) {
        if (entry.isString())
            m_featured.push_back(entry.toString());
    }
}

void Catalog::loadSources()
{
    // The native repositories and the Flatpak remotes, one list for the
    // sources page. Both answer on this loop as they arrive.
    m_packageKit.catalog().repositories(0, [this](const std::vector<titanium::packagekit::Repository>& repositories,
                                                  const titanium::packagekit::Transaction::Result&) {
        std::vector<SoftwareSource> sources;
        for (const titanium::packagekit::Repository& repository : repositories) {
            SoftwareSource source;
            source.id = repository.id;
            source.name = repository.description.empty() ? repository.id : repository.description;
            source.detail = repository.id;
            source.enabled = repository.enabled;
            source.flatpak = false;
            sources.push_back(std::move(source));
        }
        for (const SoftwareSource& flatpak : m_flatpakSources)
            sources.push_back(flatpak);
        m_sources = std::move(sources);
        sourcesChanged.emit();
    });
}

} // namespace store
