// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "window/storewindow.h"

#include <algorithm>

#include "base/application_registry.h"
#include "base/dbus.h"
#include "base/timer.h"
#include "pages/appdetailspage.h"
#include "pages/categorypage.h"
#include "pages/discoverpage.h"
#include "pages/downloadspage.h"
#include "pages/installedpage.h"
#include "pages/sideloadpage.h"
#include "pages/sourcespage.h"
#include "pages/updatespage.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/search_field.h"
#include "ui/sidebar_divider.h"
#include "ui/theme.h"
#include "ui/color_provider.h"
#include "ui/application.h"
#include "ui/dialog_window.h"
#include "ui/window_header.h"

#include "base/i18n.h"

using namespace titanium::ui;
using titanium::i18n::tr;
using namespace titanium;

namespace store {

namespace {

// What a finished task says in the notification centre: the verb of its
// kind in the past tense, or the failure in the backend's own words.
std::string taskSummary(const OperationManager::Task& task, bool* failed)
{
    using Kind = OperationManager::Kind;
    *failed = task.state == OperationManager::Task::State::Failed;
    if (*failed)
        return task.name;
    switch (task.kind) {
    case Kind::InstallNative:
    case Kind::InstallLocalDeb:
    case Kind::InstallFlatpak:
    case Kind::InstallFlatpakRef:
    case Kind::InstallFlatpakBundle:
        return titanium::i18n::format(tr("{name} installed"), {{"name", task.name}});
    case Kind::UpdateNative:
    case Kind::UpdateFlatpak:
        return titanium::i18n::format(tr("{name} updated"), {{"name", task.name}});
    case Kind::RemoveNative:
    case Kind::RemoveFlatpak:
        return titanium::i18n::format(tr("{name} removed"), {{"name", task.name}});
    }
    return task.name;
}

} // namespace

// The window's root: the sidebar, its divider, and the page column with
// its header. The page itself is swapped by StoreWindow.
class StoreWindow::Root : public View
{
public:
    Root(StoreWindow& store)
        : m_store(store)
    {
        setClipsChildren(true);
        m_sidebar = addChild<StoreSidebar>(store);
        m_divider = addChild<SidebarDivider>(150, 320, 190);
        m_divider->setSidebarWidth(m_sidebarWidth);
        // The width follows the drag; the layout answers it.
        m_divider->onResized = [this](double width) {
            m_sidebarWidth = width;
            requestLayout();
        };
        m_divider->onFinished = [this](double width) {
            m_sidebarWidth = width;
            requestLayout();
        };
        m_column = addChild<Column>();
        m_header = m_column->addChild<WindowHeader>(44);
        m_headerRow = m_header->setContent<Row>();
        m_headerRow->setMargins(Margins{0, 8, 0, 8});
        m_title = m_headerRow->addChild<Label>(tr("App Store"));
        m_title->setWeight(600);
        m_headerRow->addStretch();
        m_search = m_headerRow->addChild<SearchField>(tr("Search applications"));
        m_search->setLayoutHints({.preferredWidth = 260});
        m_page = m_column->addChild<View>();
        m_page->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    }

    StoreSidebar* sidebar() const { return m_sidebar; }
    View* pageArea() const { return m_page; }
    SearchField* searchField() const { return m_search; }
    Label* titleLabel() const { return m_title; }

    void layout() override;

private:
    StoreWindow& m_store;
    StoreSidebar* m_sidebar = nullptr;
    SidebarDivider* m_divider = nullptr;
    Column* m_column = nullptr;
    WindowHeader* m_header = nullptr;
    Row* m_headerRow = nullptr;
    Label* m_title = nullptr;
    SearchField* m_search = nullptr;
    View* m_page = nullptr;
    double m_sidebarWidth = 190;
};

// The sidebar's one entry.
class SidebarItem : public View
{
public:
    SidebarItem(std::string icon, std::string text)
        : m_icon(std::move(icon))
    {
        m_glyph = addChild<Icon>(std::move(m_icon));
        m_glyph->setSize(16);
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(Theme::current().fontSize() * 0.95);
    }

    void setChecked(bool checked)
    {
        if (checked == m_checked)
            return;
        m_checked = checked;
        m_label->setWeight(m_checked ? 600 : 400);
        requestPaint();
    }

    std::function<void()> onClicked;

protected:
    SizeF sizeHint() const override
    {
        const double height = Theme::current().fontSize() + 20;
        return {100, height};
    }
    bool acceptsPointer() const override { return true; }

    void layout() override
    {
        const double height = sizeHint().height;
        m_glyph->setGeometry({16, (height - 16) / 2, 16, 16});
        const SizeF text = m_label->sizeHint();
        m_label->setGeometry({40, (height - text.height) / 2, text.width, text.height});
    }

    void paint(Painter& painter) override
    {
        if (!m_hovered && !m_checked)
            return;
        const Theme& theme = Theme::current();
        const RectF plate = localRect().adjusted(8, 2, -8, -2);
        painter.fillRoundedRect(plate, theme.smallRadius,
                                m_checked ? theme.highlight
                                          : color(ColorId::Text).withAlpha(theme.darkMode ? 0.06 : 0.05));
    }

    void pointerEnter() override
    {
        m_hovered = true;
        requestPaint();
    }
    void pointerLeave() override
    {
        m_hovered = false;
        requestPaint();
    }
    void pointerRelease(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left || !localRect().contains(event.position))
            return;
        if (onClicked)
            onClicked();
    }

private:
    std::string m_icon;
    Icon* m_glyph = nullptr;
    Label* m_label = nullptr;
    bool m_checked = false;
    bool m_hovered = false;
};

// The sections of the store, one under the other.
class StoreSidebar : public View
{
public:
    StoreSidebar(StoreWindow& store)
    {
        setClipsChildren(true);
        const Theme& theme = Theme::current();
        auto* top = addChild<Column>();
        top->setMargins(Margins{0, 8, 12, 4});
        top->setSpacing(2);
        addSection(top, "discover", "compass", tr("Discover"));
        addSection(top, "installed", "applications", tr("Installed"));
        addSection(top, "updates", "software-update-available", tr("Updates"));
        addSection(top, "downloads", "folder-download", tr("Downloads"));
        addSection(top, "sources", "server", tr("Sources"));
        (void)theme;

        auto* categories = addChild<Column>();
        categories->setMargins(Margins{0, 12, 12, 4});
        categories->setSpacing(2);
        for (const auto& [id, name, icon] : std::vector<std::tuple<const char*, const char*, const char*>> {
                     {"category-game", titanium::i18n::trNoop("Games"), "applications-games"},
                     {"category-development", titanium::i18n::trNoop("Development"), "applications-development"},
                     {"category-graphics", titanium::i18n::trNoop("Graphics"), "applications-graphics"},
                     {"category-audiovideo", titanium::i18n::trNoop("Multimedia"), "applications-multimedia"},
                     {"category-network", titanium::i18n::trNoop("Internet"), "applications-internet"},
                     {"category-office", titanium::i18n::trNoop("Productivity"), "applications-office"},
                     {"category-science", titanium::i18n::trNoop("Education"), "applications-science"},
                     {"category-utility", titanium::i18n::trNoop("Utilities"), "applications-utilities"},
             }) {
            SidebarItem* item = categories->addChild<SidebarItem>(icon, tr(name));
            item->onClicked = [&store, id] { store.showSection(id); };
            m_items.emplace_back(id, item);
        }

        m_store = &store;
    }

    void setChecked(const std::string& section)
    {
        for (auto& [id, item] : m_items)
            item->setChecked(id == section);
    }

protected:
    void layout() override
    {
        double y = 0;
        for (const std::unique_ptr<View>& child : children()) {
            const double height = child->sizeHint().height;
            child->setGeometry({0, y, geometry().width, height});
            y += height;
        }
    }

private:
    void addSection(Column* column, const char* id, const char* icon, const std::string& text)
    {
        SidebarItem* item = column->addChild<SidebarItem>(icon, text);
        item->onClicked = [this, id] {
            if (m_store)
                m_store->showSection(id);
        };
        m_items.emplace_back(id, item);
    }

    StoreWindow* m_store = nullptr;
    std::vector<std::pair<std::string, SidebarItem*>> m_items;
};

void StoreWindow::Root::layout()
{
    m_sidebar->setGeometry({0, 0, m_sidebarWidth, geometry().height});
    m_divider->setGeometry({m_sidebarWidth, 0, SidebarDivider::kWidth, geometry().height});
    m_divider->setSidebarWidth(m_sidebarWidth);
    const double columnX = m_sidebarWidth + SidebarDivider::kWidth;
    m_column->setGeometry({columnX, 0, geometry().width - columnX, geometry().height});
    View::layout();
}

StoreWindow::StoreWindow()
{
    m_window = std::make_unique<ui::Window>();
    m_window->setTitle(tr("App Store"));
    m_window->resize({982, 640});
    m_window->setMinimumSize({700, 480});
    m_window->setRestoresSize("main");

    m_flatpak = std::make_unique<FlatpakWorker>(&Application::instance()->loop());
    m_catalog = std::make_unique<Catalog>(&Application::instance()->loop(),
                                          base::dbus::Connection::system(), m_flatpak.get());
    m_operations = std::make_unique<OperationManager>(m_catalog.get(), m_flatpak.get());

    // A finished operation says so in the notification centre too, through
    // the session's server; each one replaces the last, so the centre holds
    // the store's most recent answer and never a pile of them.
    m_subscriptions.push_back(m_operations->finished.connect([this](size_t index) {
        const std::vector<OperationManager::Task>& tasks = m_operations->tasks();
        if (index >= tasks.size())
            return;
        const OperationManager::Task& task = tasks[index];
        if (task.state != OperationManager::Task::State::Done
            && task.state != OperationManager::Task::State::Failed)
            return;
        notifyFinished(task);
    }));

    m_root = new Root(*this);
    m_sidebar = m_root->sidebar();
    m_window->setContentView(std::unique_ptr<View>(m_root));

    buildPages();

    // The search field answers when the typing pauses.
    static base::Timer searchTimer;
    searchTimer.setSingleShot(true);
    m_root->searchField()->onTextChanged = [this] {
        searchTimer.onTimeout = [this] { search(m_root->searchField()->text()); };
        searchTimer.start(std::chrono::milliseconds(180));
    };

    m_catalog->start();
    showSection("discover");
}

StoreWindow::~StoreWindow() = default;

void StoreWindow::notifyFinished(const OperationManager::Task& task)
{
    // The session's notification server, if one is running; a session
    // without one simply does not see this.
    base::dbus::Connection* bus = base::dbus::Connection::session();
    if (!bus)
        return;
    base::dbus::Proxy server(bus, "org.freedesktop.Notifications",
                             "/org/freedesktop/Notifications", "org.freedesktop.Notifications");
    server.setTimeout(std::chrono::seconds(2));

    bool failed = false;
    const std::string summary = taskSummary(task, &failed);
    const std::string body = failed ? task.status : task.detail;
    base::dbus::VariantMap hints {
            {"urgency", base::dbus::Variant(uint8_t(0))},
            {"desktop-entry", base::dbus::Variant(std::string("titanium-store"))},
    };
    m_notificationCall = server.callAsync(
            "Notify",
            [this](const base::dbus::Reply& reply) {
                if (!reply.isError())
                    m_notificationId = reply.value<uint32_t>().value_or(0);
            },
            std::string("Titanium App Store"), m_notificationId,
            std::string("system-software-install"), summary, body,
            std::vector<std::string>{}, hints, int32_t(-1));
}

void StoreWindow::buildPages()
{
    View* area = m_root->pageArea();
    m_discover = new DiscoverPage(*this);
    m_category = new CategoryPage(*this);
    m_installed = new InstalledPage(*this);
    m_updates = new UpdatesPage(*this);
    m_downloads = new DownloadsPage(*this);
    m_sources = new SourcesPage(*this);
    m_details = new AppDetailsPage(*this);
    m_sideload = new SideloadPage(*this);
    for (View* page : {static_cast<View*>(m_discover), static_cast<View*>(m_category),
                       static_cast<View*>(m_installed), static_cast<View*>(m_updates),
                       static_cast<View*>(m_downloads), static_cast<View*>(m_sources),
                       static_cast<View*>(m_details), static_cast<View*>(m_sideload)}) {
        page->setVisible(false);
        page->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
        area->addChild(std::unique_ptr<View>(page));
    }
}

void StoreWindow::showSection(const std::string& section)
{
    m_currentSection = section;
    m_sidebar->setChecked(section);
    View* shown = m_discover;
    if (section == "installed")
        shown = m_installed;
    else if (section == "updates")
        shown = m_updates;
    else if (section == "downloads")
        shown = m_downloads;
    else if (section == "sources")
        shown = m_sources;
    else if (section.rfind("category-", 0) == 0)
        shown = m_category;
    for (const std::unique_ptr<View>& page : m_root->pageArea()->children())
        page->setVisible(page.get() == shown);
    if (section.rfind("category-", 0) == 0) {
        static const std::map<std::string, std::string> sections = {
                {"category-game", "Game"},
                {"category-development", "Development"},
                {"category-graphics", "Graphics"},
                {"category-audiovideo", "AudioVideo"},
                {"category-network", "Network"},
                {"category-office", "Office"},
                {"category-science", "Science"},
                {"category-utility", "Utility"},
        };
        const auto found = sections.find(section);
        if (found != sections.end())
            m_category->setCategory(found->second);
    }
    m_root->titleLabel()->setText(shown == m_category ? m_category->title() : tr("App Store"));
}

void StoreWindow::showRecord(const std::string& recordId)
{
    m_sidebar->setChecked({});
    for (const std::unique_ptr<View>& page : m_root->pageArea()->children())
        page->setVisible(page.get() == m_details);
    m_details->setRecord(recordId);
}

void StoreWindow::openFiles(const std::vector<std::string>& paths)
{
    if (paths.empty())
        return;
    m_sidebar->setChecked({});
    for (const std::unique_ptr<View>& page : m_root->pageArea()->children())
        page->setVisible(page.get() == m_sideload);
    m_sideload->setPath(paths.front());
}

void StoreWindow::search(const std::string& terms)
{
    m_searchTerms = terms;
    // The search answers through the category page, ranked; the empty
    // search returns to the section the user was in.
    if (terms.empty()) {
        showSection(m_currentSection.empty() ? "discover" : m_currentSection);
        return;
    }
    m_sidebar->setChecked({});
    for (const std::unique_ptr<View>& page : m_root->pageArea()->children())
        page->setVisible(page.get() == m_category);
    m_category->setSearch(terms);
}



namespace {

// Launches an installed application through the session's runtime, the way
// the launcher does.
void launchApplication(const std::string& desktopId)
{
    base::dbus::Connection* bus = base::dbus::Connection::session();
    if (!bus)
        return;
    base::dbus::Proxy runtime(bus, "org.titanium.AppRuntime", "/AppRuntime", "org.titanium.AppRuntime");
    runtime.setTimeout(std::chrono::seconds(5));
    std::shared_ptr<const base::DesktopEntry> entry = base::ApplicationRegistry::instance().byId(desktopId);
    if (!entry)
        return;
    runtime.send("launchApplication", entry->path, std::vector<std::string>{}, std::string());
}

} // namespace

void StoreWindow::primaryAction(const std::string& recordId)
{
    // Shared ownership: the answers PackageKit gives later still hold the
    // record they were asked about, whatever rebuilds happen in between.
    std::shared_ptr<const AppRecord> record = m_catalog->byId(recordId);
    if (!record || m_operations->isBusy(recordId))
        return;


    // Open what is installed and current; update what is behind.
    if (record->installed() && !record->updateAvailable()) {
        if (!record->desktopId.empty())
            launchApplication(record->desktopId);
        return;
    }
    if (record->updateAvailable()) {
        OperationManager::Task task;
        task.recordId = recordId;
        task.name = record->name;
        if (record->flatpakUpdate && !record->installedFlatpakRef.empty()) {
            task.kind = OperationManager::Kind::UpdateFlatpak;
            task.ids = {record->installedFlatpakRef};
            task.system = record->installedFlatpakSystem;
            task.detail = tr("Flatpak");
        } else if (record->native) {
            task.kind = OperationManager::Kind::UpdateNative;
            // The newest candidate's id, as the package system lists it.
            const std::string packageName = record->native->packageName;
            m_catalog->packageKit().catalog().resolve(
                    {packageName}, titanium::packagekit::filter::newest | titanium::packagekit::filter::arch,
                    [this, recordId, record, packageName](
                            const std::vector<titanium::packagekit::Package>& candidates,
                            const titanium::packagekit::Transaction::Result&) {
                        for (const titanium::packagekit::Package& candidate : candidates) {
                            if (candidate.name() != packageName)
                                continue;
                            OperationManager::Task update;
                            update.kind = OperationManager::Kind::UpdateNative;
                            update.recordId = recordId;
                            update.name = record->name;
                            update.detail = candidate.version();
                            update.ids = {candidate.id};
                            m_operations->enqueue(std::move(update));
                            return;
                        }
                    });
            return;
        }
        m_operations->enqueue(std::move(task));
        return;
    }

    // Install: the native package when a repository carries it, resolved to
    // the candidate APT itself would choose; the Flatpak otherwise.
    if (record->native) {
        const std::string packageName = record->native->packageName;
        m_catalog->packageKit().catalog().resolve(
                {packageName}, titanium::packagekit::filter::newest | titanium::packagekit::filter::arch,
                [this, recordId, record, packageName](
                        const std::vector<titanium::packagekit::Package>& candidates,
                        const titanium::packagekit::Transaction::Result&) {
                    for (const titanium::packagekit::Package& candidate : candidates) {
                        // Installed already: the record's state was stale.
                        if (candidate.name() != packageName
                            || (candidate.info & 0xffff) == 1 /* installed */)
                            continue;
                        OperationManager::Task install;
                        install.kind = OperationManager::Kind::InstallNative;
                        install.recordId = recordId;
                        install.name = record->name;
                        install.detail = candidate.version();
                        install.ids = {candidate.id};
                        m_operations->enqueue(std::move(install));
                        return;
                    }
                });
        return;
    }
    if (!record->flatpaks.empty()) {
        const AppRecord::Flatpak& flatpak = record->flatpaks.front();
        OperationManager::Task task;
        task.kind = OperationManager::Kind::InstallFlatpak;
        task.recordId = recordId;
        task.name = record->name;
        task.detail = flatpak.remote;
        task.ids = {flatpak.remote, flatpak.ref};
        task.system = flatpak.system;
        m_operations->enqueue(std::move(task));
    }
}

void StoreWindow::removeRecord(const std::string& recordId)
{
    std::shared_ptr<const AppRecord> record = m_catalog->byId(recordId);
    if (!record || !record->installed() || m_operations->isBusy(recordId))
        return;

    // A Flatpak removal takes nothing but the application itself.
    if (!record->installedFlatpakRef.empty() && !record->nativeInstalled) {
        auto* dialog = new ConfirmDialog(m_window.get(),
                                         i18n::format(tr("Remove {name}?"), {{"name", record->name}}),
                                         i18n::format(tr("{name} will be removed."), {{"name", record->name}}));
        dialog->setConfirmText(tr("Remove"));
        dialog->setDestructive(true);
        const std::string ref = record->installedFlatpakRef;
        const bool system = record->installedFlatpakSystem;
        dialog->onAccepted = [this, recordId, record, ref, system] {
            OperationManager::Task task;
            task.kind = OperationManager::Kind::RemoveFlatpak;
            task.recordId = recordId;
            task.name = record->name;
            task.ids = {ref};
            task.system = system;
            m_operations->enqueue(std::move(task));
        };
        dialog->show();
        return;
    }

    if (!record->native)
        return;

    // A native removal asks what it would take first: the simulation
    // answers with every package that goes with it, and the store refuses
    // to remove the Titanium desktop's own components.
    const std::string packageName = record->native->packageName;
    m_catalog->packageKit().catalog().resolve(
            {packageName}, titanium::packagekit::filter::installed,
            [this, recordId, record, packageName](
                    const std::vector<titanium::packagekit::Package>& candidates,
                    const titanium::packagekit::Transaction::Result&) {
                std::string installedId;
                for (const titanium::packagekit::Package& candidate : candidates) {
                    if (candidate.name() == packageName) {
                        installedId = candidate.id;
                        break;
                    }
                }
                if (installedId.empty())
                    return;

                auto* dialog = new ConfirmDialog(
                        m_window.get(), i18n::format(tr("Remove {name}?"), {{"name", record->name}}),
                        tr("What the removal would take is being looked up..."));
                dialog->setConfirmText(tr("Remove"));
                dialog->setDestructive(true);

                auto simulation = std::make_shared<titanium::packagekit::Operation>();
                auto taken = std::make_shared<std::vector<std::string>>();
                simulation->onPackages = [taken](const std::vector<titanium::packagekit::Package>& packages) {
                    for (const titanium::packagekit::Package& package : packages) {
                        // PK_INFO_ENUM_REMOVE (28) is what 1.3's simulated
                        // transactions report for what goes; REMOVING (13)
                        // is the older answer.
                        const uint32_t info = package.info & 0xffff;
                        if (info == 28 || info == 13)
                            taken->push_back(package.id);
                    }
                };
                simulation->onFinished = [this, dialog, recordId, record, packageName, taken,
                                          simulation](const titanium::packagekit::Operation::Result& result) {
                    if (!result.success) {
                        dialog->setText(tr("The removal could not be checked. Nothing was removed."));
                        dialog->setCancelVisible(false);
                        return;
                    }
                    // The desktop's own components never go through the
                    // store; the consequence is said plainly.
                    for (const std::string& id : *taken) {
                        const std::string name = id.substr(0, id.find(';'));
                        if (name.rfind("titanium-", 0) == 0) {
                            dialog->setText(i18n::format(
                                    tr("Removing {name} would also remove {other}, which the Titanium "
                                       "desktop needs. It is not removed from here."),
                                    {{"name", record->name}, {"other", name}}));
                            dialog->setCancelVisible(false);
                            return;
                        }
                    }
                    if (taken->size() <= 1) {
                        dialog->setText(i18n::format(tr("{name} will be removed."), {{"name", record->name}}));
                    } else {
                        dialog->setText(i18n::format(
                                tr("{name} will be removed, together with the {count} packages that "
                                   "only it needs."),
                                {{"name", record->name}, {"count", std::to_string(taken->size() - 1)}}));
                    }
                    dialog->onAccepted = [this, recordId, record, taken] {
                        OperationManager::Task task;
                        task.kind = OperationManager::Kind::RemoveNative;
                        task.recordId = recordId;
                        task.name = record->name;
                        task.ids = *taken;
                        m_operations->enqueue(std::move(task));
                    };
                };
                simulation->simulateRemoval({installedId}, true);
                dialog->show();
            });
}

} // namespace store
