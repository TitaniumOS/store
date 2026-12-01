// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/updatespage.h"

#include <algorithm>

#include "base/i18n.h"
#include "catalog/apprecord.h"
#include "catalog/catalog.h"
#include "operations/operationmanager.h"
#include "ui/button.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/appwidgets.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

namespace {

// One update: what is installed, what supersedes it, and the button that
// takes it.
class UpdateRow : public View
{
public:
    UpdateRow(StoreWindow& store, const Catalog::Update& update)
        : m_store(store)
        , m_update(update)
    {
        std::shared_ptr<const AppRecord> record = store.catalog().byId(update.recordId);
        m_icon = addChild<AppIcon>(40);
        m_icon->setIcon(record ? record->icon : std::string());
        m_name = addChild<Label>(update.name);
        m_name->setWeight(600);
        m_versions = addChild<Label>();
        m_versions->setColor(ColorId::DisabledText);
        m_versions->setFontSize(Theme::current().smallFontSize());
        m_versions->setText(update.currentVersion.empty()
                                    ? update.newVersion
                                    : update.currentVersion + "  →  " + update.newVersion);
        m_detail = addChild<Label>(update.flatpak ? tr("Flatpak") : tr("System package"));
        m_detail->setColor(ColorId::DisabledText);
        m_detail->setFontSize(Theme::current().smallFontSize());
        m_button = addChild<InstallButton>();
    }

    void refresh()
    {
        if (m_store.operations().isBusy(m_update.recordId))
            m_button->setState(InstallButton::State::Progress, -1);
        else
            m_button->setState(InstallButton::State::Update);
    }

protected:
    SizeF sizeHint() const override { return {100, 58}; }
    bool acceptsPointer() const override { return true; }

    void layout() override
    {
        const RectF bounds = localRect();
        const double inset = 12;
        m_icon->setGeometry({inset, (bounds.height - 40) / 2, 40, 40});
        const double textX = inset + 40 + 12;
        const double buttonWidth = m_button->sizeHint().width;
        const double textWidth = std::max(0.0, bounds.width - textX - buttonWidth - inset * 2);
        const SizeF name = m_name->sizeHint();
        const SizeF versions = m_versions->sizeHint();
        const SizeF detail = m_detail->sizeHint();
        double y = (bounds.height - name.height - versions.height - detail.height - 6) / 2;
        if (y < inset / 2)
            y = inset / 2;
        m_name->setGeometry({textX, y, textWidth, name.height});
        m_versions->setGeometry({textX, y + name.height + 1, textWidth, versions.height});
        m_detail->setGeometry({textX, y + name.height + versions.height + 4, textWidth, detail.height});
        const SizeF button = m_button->sizeHint();
        m_button->setGeometry({bounds.width - button.width - inset,
                               (bounds.height - button.height) / 2, button.width, button.height});
    }

    void paint(Painter& painter) override
    {
        if (!m_hovered)
            return;
        const Theme& theme = Theme::current();
        painter.fillRoundedRect(localRect().adjusted(4, 2, -4, -2), theme.bigRadius,
                                color(ColorId::Text).withAlpha(theme.darkMode ? 0.05 : 0.04));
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
        if (event.button == MouseButton::Left && localRect().contains(event.position))
            m_store.showRecord(m_update.recordId);
    }

private:
    StoreWindow& m_store;
    Catalog::Update m_update;
    AppIcon* m_icon = nullptr;
    Label* m_name = nullptr;
    Label* m_versions = nullptr;
    Label* m_detail = nullptr;
    InstallButton* m_button = nullptr;
    bool m_hovered = false;
};

} // namespace

UpdatesPage::UpdatesPage(StoreWindow& store)
    : m_store(store)
{
    m_scroll = addChild<ScrollView>();
    m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    m_content = m_scroll->setContent<Column>();
    m_content->setMargins(Margins{0, 10, 0, 24});
    m_content->setSpacing(2);

    m_empty = addChild<Label>(tr("Everything is up to date."));
    m_empty->setColor(ColorId::DisabledText);
    m_empty->setWrap(true);
    m_empty->setTextAlignment(Label::TextAlignment::Center);
    m_empty->setLayoutHints({.fillWidth = true, .alignment = Alignment::Center});

    // The header: the whole-page action beside a fresh check.
    m_header = m_content->addChild<Row>();
    m_header->setMargins(Margins{8, 4, 8, 10});
    m_header->setSpacing(8);
    auto* heading = static_cast<Row*>(m_header)->addChild<Label>(tr("Updates"));
    heading->setWeight(600);
    static_cast<Row*>(m_header)->addStretch();
    auto* check = static_cast<Row*>(m_header)->addChild<Button>(tr("Check again"));
    check->onClicked = [this] { checkAgain(); };
    auto* all = static_cast<Row*>(m_header)->addChild<Button>(tr("Update all"));
    all->onClicked = [this] { updateAll(); };
    m_updateAll = all;

    m_subscriptions.push_back(m_store.catalog().changed.connect([this] {
        m_dirty = true;
        requestLayout();
    }));
    m_subscriptions.push_back(m_store.operations().changed.connect([this] {
        m_dirty = true;
        requestLayout();
    }));
    refresh();
}

void UpdatesPage::refresh()
{
    for (View* view : m_dynamic)
        delete m_content->takeChild(view).release();
    m_dynamic.clear();

    const std::vector<Catalog::Update> updates = m_store.catalog().updates();
    m_updateAll->setVisible(!updates.empty());
    m_updateAll->setEnabled(!updates.empty());
    m_empty->setVisible(updates.empty());
    for (const Catalog::Update& update : updates) {
        auto* row = m_content->addChild<UpdateRow>(m_store, update);
        row->setLayoutHints({.fillWidth = true, .preferredHeight = 58});
        row->refresh();
        m_dynamic.push_back(row);
    }
}

void UpdatesPage::updateAll()
{
    // The native candidates resolve to the ids APT itself would choose and
    // go as one transaction; each Flatpak updates in its own.
    const std::vector<Catalog::Update> updates = m_store.catalog().updates();
    std::vector<std::string> names;
    for (const Catalog::Update& update : updates) {
        if (update.flatpak) {
            if (m_store.operations().isBusy(update.recordId))
                continue;
            OperationManager::Task task;
            task.kind = OperationManager::Kind::UpdateFlatpak;
            task.recordId = update.recordId;
            task.name = update.name;
            task.detail = tr("Flatpak");
            task.ids = {update.flatpakRef};
            m_store.operations().enqueue(std::move(task));
        } else if (!update.packageName.empty()) {
            names.push_back(update.packageName);
        }
    }
    if (names.empty())
        return;
    m_store.catalog().packageKit().catalog().resolve(
            names, titanium::packagekit::filter::newest | titanium::packagekit::filter::arch,
            [this, names](const std::vector<titanium::packagekit::Package>& candidates,
                          const titanium::packagekit::Transaction::Result&) {
                OperationManager::Task task;
                task.kind = OperationManager::Kind::UpdateNative;
                task.name = tr("System updates");
                for (const titanium::packagekit::Package& candidate : candidates) {
                    if (std::find(names.begin(), names.end(), candidate.name()) != names.end()
                        && (candidate.info & 0xffff) != 1 /* installed */)
                        task.ids.push_back(candidate.id);
                }
                if (task.ids.empty())
                    return;
                m_store.operations().enqueue(std::move(task));
            });
}

void UpdatesPage::checkAgain()
{
    // The package lists are fetched, then the updates listed; the Flatpak
    // remotes answer their own check beside them.
    m_store.catalog().packageKit().check(true);
    m_store.catalog().checkFlatpakUpdates();
}

void UpdatesPage::layout()
{
    const RectF bounds = localRect();
    m_scroll->setGeometry(bounds);
    m_empty->setGeometry(bounds.adjusted(48, 24, -48, -24));
    View::layout();
    if (m_dirty) {
        m_dirty = false;
        refresh();
        View::layout();
    }
}

void UpdatesPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), Theme::current().background);
}

} // namespace store
