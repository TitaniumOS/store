// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/sourcespage.h"

#include "base/i18n.h"
#include "catalog/apprecord.h"
#include "catalog/catalog.h"
#include "ui/button.h"
#include "ui/icon.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "widgets/appwidgets.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

namespace {

// A plate of the page: its content on the theme's second background.
class Card : public View
{
public:
    Card()
    {
        m_column = addChild<Column>();
        m_column->setMargins(Margins{16, 12, 16, 12});
        m_column->setSpacing(4);
    }

    Column* content() const { return m_column; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        painter.fillRoundedRect(localRect().adjusted(4, 2, -4, -2), theme.bigRadius, theme.secondBackground);
    }

private:
    Column* m_column = nullptr;
};

// One source: its name, its detail, and its enablement where the package
// system allows the change.
class SourceRow : public View
{
public:
    SourceRow(StoreWindow& store, const SoftwareSource& source)
        : m_source(source)
    {
        m_icon = addChild<Icon>(source.flatpak ? "application-x-flatpak" : "server", 18);
        m_name = addChild<Label>(source.name);
        m_name->setWeight(600);
        m_detail = addChild<Label>(source.detail.empty() ? source.id : source.detail);
        m_detail->setColor(ColorId::DisabledText);
        m_detail->setFontSize(Theme::current().smallFontSize());
        m_switch = addChild<Switch>();
        m_switch->setChecked(source.enabled);
        m_switch->onToggled = [&store, this](bool enabled) {
            if (m_source.flatpak) {
                // The Flatpak remote's own change; the catalog re-answers
                // through the worker when it is done.
                store.flatpak().setRemoteEnabled(
                        m_source.id, m_source.system, enabled, [this, enabled](const std::string& error) {
                            if (!error.empty())
                                m_switch->setChecked(!enabled);
                        });
            } else {
                // A native repository, through PackageKit's authorized
                // change.
                store.catalog().packageKit().catalog().setRepositoryEnabled(
                        m_source.id, enabled,
                        [this, enabled](const titanium::packagekit::Transaction::Result& result) {
                            if (!result.success)
                                m_switch->setChecked(!enabled);
                        });
            }
        };
    }

protected:
    SizeF sizeHint() const override { return {100, 52}; }

    void layout() override
    {
        const RectF bounds = localRect();
        const double inset = 12;
        m_icon->setGeometry({inset, (bounds.height - 18) / 2, 18, 18});
        const double textX = inset + 18 + 10;
        const SizeF control = m_switch->sizeHint();
        const double textWidth = std::max(0.0, bounds.width - textX - control.width - inset);
        const SizeF name = m_name->sizeHint();
        const SizeF detail = m_detail->sizeHint();
        m_name->setGeometry({textX, (bounds.height - name.height - detail.height - 2) / 2,
                             textWidth, name.height});
        m_detail->setGeometry({textX,
                               (bounds.height - name.height - detail.height - 2) / 2 + name.height + 2,
                               textWidth, detail.height});
        m_switch->setGeometry({bounds.width - control.width - inset,
                               (bounds.height - control.height) / 2, control.width, control.height});
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        painter.fillRoundedRect(localRect().adjusted(4, 2, -4, -2), theme.bigRadius, theme.secondBackground);
    }

private:
    SoftwareSource m_source;
    Icon* m_icon = nullptr;
    Label* m_name = nullptr;
    Label* m_detail = nullptr;
    Switch* m_switch = nullptr;
};

} // namespace

SourcesPage::SourcesPage(StoreWindow& store)
    : m_store(store)
{
    m_scroll = addChild<ScrollView>();
    m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    m_content = m_scroll->setContent<Column>();
    m_content->setMargins(Margins{0, 10, 0, 24});
    m_content->setSpacing(4);

    m_subscriptions.push_back(m_store.catalog().sourcesChanged.connect([this] {
        m_dirty = true;
        requestLayout();
    }));

    // Whether Flathub is configured answers first; the card shows until it
    // is.
    m_store.flatpak().hasFlathub([this](bool present) {
        m_flathubPresent = present;
        m_dirty = true;
        requestLayout();
    });
    refresh();
}

void SourcesPage::refresh()
{
    for (View* view : m_dynamic)
        delete m_content->takeChild(view).release();
    m_dynamic.clear();
    m_flathubCard = nullptr;
    m_flathubStatus = nullptr;

    const std::vector<SoftwareSource> sources = m_store.catalog().softwareSources();

    auto* nativeHeading = m_content->addChild<SectionHeading>(tr("System repositories"));
    m_dynamic.push_back(nativeHeading);
    bool anyNative = false;
    for (const SoftwareSource& source : sources) {
        if (source.flatpak)
            continue;
        anyNative = true;
        auto* row = m_content->addChild<SourceRow>(m_store, source);
        row->setLayoutHints({.fillWidth = true, .preferredHeight = 52});
        m_dynamic.push_back(row);
    }
    if (!anyNative) {
        auto* none = m_content->addChild<Label>(
                tr("The package system did not answer its repositories."));
        none->setColor(ColorId::DisabledText);
        none->setLayoutHints({.margins = Margins{8, 2, 8, 2}});
        m_dynamic.push_back(none);
    }

    auto* flatpakHeading = m_content->addChild<SectionHeading>(tr("Flatpak remotes"));
    m_dynamic.push_back(flatpakHeading);
    bool anyFlatpak = false;
    for (const SoftwareSource& source : sources) {
        if (!source.flatpak)
            continue;
        anyFlatpak = true;
        auto* row = m_content->addChild<SourceRow>(m_store, source);
        row->setLayoutHints({.fillWidth = true, .preferredHeight = 52});
        m_dynamic.push_back(row);
    }
    if (!anyFlatpak) {
        auto* none = m_content->addChild<Label>(tr("No Flatpak repository is configured."));
        none->setColor(ColorId::DisabledText);
        none->setLayoutHints({.margins = Margins{8, 2, 8, 2}});
        m_dynamic.push_back(none);
    }

    // Flathub's offer, when the system does not have it: the configuration
    // the distribution carries, added through the authorized system helper
    // once the user accepts it.
    if (!m_flathubPresent) {
        auto* card = m_content->addChild<Card>();
        card->setLayoutHints({.fillWidth = true, .preferredHeight = -1});
        Column* column = card->content();
        auto* title = column->addChild<Label>(tr("Flathub"));
        title->setWeight(600);
        m_flathubStatus = column->addChild<Label>();
        m_flathubStatus->setColor(ColorId::DisabledText);
        m_flathubStatus->setWrap(true);
        m_flathubStatus->setLayoutHints({.fillWidth = true});
        if (m_flathubBusy) {
            m_flathubStatus->setText(tr("Configuring Flathub..."));
        } else if (!m_flathubError.empty()) {
            m_flathubStatus->setText(
                    titanium::i18n::format(tr("Flathub could not be added: {error}"),
                                           {{"error", m_flathubError}}));
        } else {
            m_flathubStatus->setText(
                    tr("The Flatpak repository many applications are distributed through. Adding "
                       "it configures the repository and downloads its application catalog."));
        }
        auto* add = column->addChild<Button>(tr("Add Flathub"));
        add->setEnabled(!m_flathubBusy);
        add->onClicked = [this] { addFlathub(); };
        m_flathubCard = card;
        m_dynamic.push_back(card);
    }
}

void SourcesPage::addFlathub()
{
    if (m_flathubBusy)
        return;
    m_flathubBusy = true;
    m_flathubError.clear();
    m_store.flatpak().addRepoFile(std::string(TITANIUM_STORE_FLATHUB_REPO),
                                  [this](const std::string& error) {
                                      m_flathubBusy = false;
                                      if (error.empty()) {
                                          m_flathubPresent = true;
                                          // The catalog of the new remote,
                                          // so the store and the launcher
                                          // see what it carries.
                                          m_store.flatpak().refreshAppstream(
                                                  true, [this](const std::string&) {
                                                      m_store.catalog().refreshInstalled();
                                                  });
                                      } else {
                                          m_flathubError = error;
                                      }
                                      m_dirty = true;
                                      requestLayout();
                                  });
    m_dirty = true;
    requestLayout();
}

void SourcesPage::layout()
{
    View::layout();
    if (m_dirty) {
        m_dirty = false;
        refresh();
        View::layout();
    }
}

void SourcesPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), Theme::current().background);
}

} // namespace store
