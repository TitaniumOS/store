// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "backends/flatpakworker.h"
#include "catalog/catalog.h"
#include "operations/operationmanager.h"
#include "base/dbus.h"
#include "base/signal.h"
#include "ui/window.h"

namespace store {

namespace ui = titanium::ui;

class StoreSidebar;
class DiscoverPage;
class CategoryPage;
class InstalledPage;
class UpdatesPage;
class DownloadsPage;
class SourcesPage;
class AppDetailsPage;
class SideloadPage;

// The App Store window: a sidebar of sections, a header that carries the
// search field, and the pages the sections and the search answer with.
class StoreWindow
{
public:
    StoreWindow();
    ~StoreWindow();

    ui::Window* window() const { return m_window.get(); }

    // A package file the desktop handed over: .deb, .flatpak, .flatpakref
    // or .flatpakrepo, opened for inspection and, after the user's
    // confirmation, installation.
    void openFiles(const std::vector<std::string>& paths);
    // Shows a record's page; the lists call this and the details page
    // links back.
    void showRecord(const std::string& recordId);
    // Shows one of the sidebar's pages.
    void showSection(const std::string& section);

    Catalog& catalog() { return *m_catalog; }
    OperationManager& operations() { return *m_operations; }
    FlatpakWorker& flatpak() { return *m_flatpak; }

    void search(const std::string& terms);

    // The action of a record's button: Install from its best source, Open
    // the installed application, or Update what is behind. The choice of
    // the native source resolves the real candidate through APT.
    void primaryAction(const std::string& recordId);
    // Removes a record's installation, after the confirmation dialog that
    // says what the removal would take with it.
    void removeRecord(const std::string& recordId);

private:
    class Root;
    void buildPages();
    // A task's ending in the session's notification centre.
    void notifyFinished(const OperationManager::Task& task);

    std::unique_ptr<ui::Window> m_window;
    std::unique_ptr<FlatpakWorker> m_flatpak;
    std::unique_ptr<Catalog> m_catalog;
    std::unique_ptr<OperationManager> m_operations;
    Root* m_root = nullptr;
    StoreSidebar* m_sidebar = nullptr;
    DiscoverPage* m_discover = nullptr;
    CategoryPage* m_category = nullptr;
    InstalledPage* m_installed = nullptr;
    UpdatesPage* m_updates = nullptr;
    DownloadsPage* m_downloads = nullptr;
    SourcesPage* m_sources = nullptr;
    AppDetailsPage* m_details = nullptr;
    SideloadPage* m_sideload = nullptr;
    std::string m_currentSection;
    std::string m_searchTerms;
    std::vector<titanium::base::Subscription> m_subscriptions;
    // The notification the next one replaces; 0 replaces nothing. The call
    // on its way dies with the window, before its answer could arrive.
    uint32_t m_notificationId = 0;
    titanium::base::dbus::PendingCall m_notificationCall;
};

} // namespace store
