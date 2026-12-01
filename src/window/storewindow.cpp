// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "window/storewindow.h"

#include <algorithm>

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
#include "ui/window_header.h"

#include "base/i18n.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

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
        m_divider = addChild<SidebarDivider>();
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

    void layout() override
    {
        const Theme& theme = Theme::current();
        const double sidebarWidth = 190;
        m_sidebar->setGeometry({0, 0, sidebarWidth, geometry().height});
        m_divider->setGeometry({sidebarWidth, 0, 1, geometry().height});
        m_column->setGeometry({sidebarWidth + 1, 0, geometry().width - sidebarWidth - 1,
                               geometry().height});
        View::layout();
    }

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
        top->setMargins(Margins::all(0, 8, 12, 4));
        top->setSpacing(2);
        addSection(top, "discover", "compass", tr("Discover"));
        addSection(top, "installed", "applications", tr("Installed"));
        addSection(top, "updates", "software-update-available", tr("Updates"));
        addSection(top, "downloads", "folder-download", tr("Downloads"));
        addSection(top, "sources", "server", tr("Sources"));
        (void)theme;

        auto* categories = addChild<Column>();
        categories->setMargins(Margins::all(0, 12, 12, 4));
        categories->setSpacing(2);
        for (const auto& [id, name, icon] : std::vector<std::tuple<const char*, const char*, const char*>> {
                     {"category-game", i18n::trNoop("Games"), "applications-games"},
                     {"category-development", i18n::trNoop("Development"), "applications-development"},
                     {"category-graphics", i18n::trNoop("Graphics"), "applications-graphics"},
                     {"category-audiovideo", i18n::trNoop("Multimedia"), "applications-multimedia"},
                     {"category-network", i18n::trNoop("Internet"), "applications-internet"},
                     {"category-office", i18n::trNoop("Productivity"), "applications-office"},
                     {"category-science", i18n::trNoop("Education"), "applications-science"},
                     {"category-utility", i18n::trNoop("Utilities"), "applications-utilities"},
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
        for (View* child : children()) {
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
    for (View* page : m_root->pageArea()->children())
        page->setVisible(page == shown);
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
    for (View* page : m_root->pageArea()->children())
        page->setVisible(page == m_details);
    m_details->setRecord(recordId);
}

void StoreWindow::openFiles(const std::vector<std::string>& paths)
{
    if (paths.empty())
        return;
    m_sidebar->setChecked({});
    for (View* page : m_root->pageArea()->children())
        page->setVisible(page == m_sideload);
    m_sideload->setPath(paths.front());
}

PLACEHOLDER_SEARCH
    m_searchTerms = terms;
    // The search answers through the category page, ranked; the empty
    // search returns to the section the user was in.
    if (terms.empty()) {
        showSection(m_currentSection.empty() ? "discover" : m_currentSection);
        return;
    }
    m_sidebar->setChecked({});
    for (View* page : m_root->pageArea()->children())
        page->setVisible(page == m_category);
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
    std::shared_ptr<const titanium::base::DesktopEntry> entry =
            titanium::base::ApplicationRegistry::instance().byId(desktopId);
    if (!entry)
        return;
    runtime.callAsync("launchApplication",
                      [](const titanium::base::dbus::Reply&) {},
                      entry->path, std::vector<std::string>{}, std::string());
}

} // namespace

void StoreWindow::primaryAction(const std::string& recordId)
{
    const AppRecord* record = m_catalog->byId(recordId);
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
            // The up-to-date id, as the package system lists it.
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

    // Install: the native package when a repository carries it, resolved
    // to the candidate APT itself would choose; the Flatpak otherwise.
    if (record->native) {
        const std::string packageName = record->native->packageName;
        m_catalog->packageKit().catalog().resolve(
                {packageName}, titanium::packagekit::filter::newest | titanium::packagekit::filter::arch,
                [this, recordId, record, packageName](
                        const std::vector<titanium::packagekit::Package>& candidates,
                        const titanium::packagekit::Transaction::Result&) {
                    for (const titanium::packagekit::Package& candidate : candidates) {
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
    const AppRecord* record = m_catalog->byId(recordId);
    if (!record || !record->installed() || m_operations->isBusy(recordId))
        return;

    // A removal asks first, and says what it would take with it: the
    // dependencies a native removal includes, or nothing but the
    // application for a Flatpak. The critical desktop components are never
    // removed through the store.
    class RemovalDialog : public ConfirmDialog {
    public:
        RemovalDialog(StoreWindow& store, const AppRecord& record)
            : ConfirmDialog(store.window())
            , m_store(store)
            , m_record(record)
        {
            setTitle(i18n::format(tr("Remove {name}?"), {{"name", record.name}}));
            setText(i18n::format(tr("{name} and everything it needs that nothing else uses will be removed."),
                                 {{"name", record.name}}));
            setOkText(tr("Remove"));
            setDestructive(true);
        }

    protected:
        void accepted() override
        {
            OperationManager::Task task;
            task.recordId = m_record.id;
            task.name = m_record.name;
            if (!m_record.installedFlatpakRef.empty()) {
                task.kind = OperationManager::Kind::RemoveFlatpak;
                task.ids = {m_record.installedFlatpakRef};
                task.system = m_record.installedFlatpakSystem;
            } else if (m_record.native) {
                task.kind = OperationManager::Kind::RemoveNative;
                // Resolved to the installed id when the removal runs.
                task.ids = {m_record.native->packageName + ";;;"};
            }
            m_store.operations().enqueue(std::move(task));
        }

    private:
        StoreWindow& m_store;
        const AppRecord& m_record;
    };

    if (!record->nativeInstalled && !record->installedFlatpakRef.empty()) {
        // A Flatpak removal takes nothing but itself.
        (new RemovalDialog(*this, *record))->show();
        return;
    }

    // A native removal: what it would take is answered by a simulation.
    if (record->native) {
        const std::string packageName = record->native->packageName;
        auto* simulation = new titanium::packagekit::Operation();
        // The dialog is kept by the window; the simulation answers first.
        class Question : public ConfirmDialog {
        public:
            Question(StoreWindow& store, const AppRecord& record,
                     std::unique_ptr<titanium::packagekit::Operation> simulation)
                : ConfirmDialog(store.window())
                , m_store(store)
                , m_record(record)
                , m_simulation(std::move(simulation))
            {
                setTitle(i18n::format(tr("Remove {name}?"), {{"name", record.name}}));
                setText(tr("What the removal would take is being looked up..."));
                setOkText(tr("Remove"));
                setDestructive(true);
            }

            void answered(const std::vector<std::string>& removed)
            {
                m_removed = removed;
                // The Titanium desktop's own components are not removed
                // through the store; the consequence is said plainly.
                for (const std::string& taken : removed) {
                    const std::string name = taken.substr(0, taken.find(';'));
                    if (name.rfind("titanium-", 0) == 0) {
                        setText(i18n::format(
                                tr("Removing {name} would also remove {other}, which the Titanium desktop needs. "
                                   "It is not removed from here."),
                                {{"name", m_record.name}, {"other", name}}));
                        setOkText({});
                        return;
                    }
                }
                if (removed.size() <= 1) {
                    setText(i18n::format(tr("{name} will be removed."), {{"name", m_record.name}}));
                } else {
                    setText(i18n::format(tr("{name} will be removed, together with the {count} packages "
                                            "that only it needs."),
                                         {{"name", m_record.name}, {"count", std::to_string(removed.size() - 1)}}));
                }
            }

        protected:
            void accepted() override
            {
                OperationManager::Task task;
                task.kind = OperationManager::Kind::RemoveNative;
                task.recordId = m_record.id;
                task.name = m_record.name;
                task.ids = m_removed;
                m_store.operations().enqueue(std::move(task));
            }

        private:
            StoreWindow& m_store;
            const AppRecord& m_record;
            std::unique_ptr<titanium::packagekit::Operation> m_simulation;
            std::vector<std::string> m_removed;
        };

        auto* question = new Question(*this, *record, std::unique_ptr<titanium::packagekit::Operation>(simulation));
        std::weak_ptr<...> // placeholder
        question->show();
    }
}

} // namespace store} // namespace storenamespace store {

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
    runtime.callAsync("launchApplication", [](const base::dbus::Reply&) {}, entry->path,
                      std::vector<std::string>{}, std::string());
}

} // namespace

void StoreWindow::primaryAction(const std::string& recordId)
{
    const AppRecord* record = m_catalog->byId(recordId);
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
            task.detail = "Flatpak";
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
                        if (candidate.name() != packageName)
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
    const AppRecord* record = m_catalog->byId(recordId);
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
                        // The D-Bus info enum: removing is 10, and it is
                        // what a removal simulation reports for what goes.
                        if ((package.info & 0xffff) == 10)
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
