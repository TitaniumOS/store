// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/discoverpage.h"

#include <memory>

#include "base/i18n.h"
#include "catalog/apprecord.h"
#include "catalog/catalog.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/appwidgets.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

namespace {

// One category entry of the landing page: an icon, a name, and the section
// it opens.
class CategoryTile : public View
{
public:
    CategoryTile(const char* icon, std::string text, std::function<void()> opened)
        : m_opened(std::move(opened))
    {
        m_glyph = addChild<Icon>(icon, 22);
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(Theme::current().smallFontSize());
    }

    std::function<void()> m_opened;

    SizeF sizeHint() const override { return {96, 76}; }

protected:
    bool acceptsPointer() const override { return true; }

    void layout() override
    {
        const RectF bounds = localRect();
        m_glyph->setGeometry({(bounds.width - 22) / 2, 14, 22, 22});
        const SizeF text = m_label->sizeHint();
        m_label->setGeometry({2, 44, bounds.width - 4, text.height});
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        if (m_hovered)
            painter.fillRoundedRect(localRect().adjusted(2, 2, -2, -2), theme.bigRadius,
                                    color(ColorId::Text).withAlpha(theme.darkMode ? 0.06 : 0.05));
        else
            painter.fillRoundedRect(localRect().adjusted(2, 2, -2, -2), theme.bigRadius, theme.secondBackground);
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
        if (event.button == MouseButton::Left && localRect().contains(event.position) && m_opened)
            m_opened();
    }

private:
    Icon* m_glyph = nullptr;
    Label* m_label = nullptr;
    bool m_hovered = false;
};

// The tiles in rows: as many as fit, wrapping.
class CategoryGrid : public View
{
public:
    explicit CategoryGrid(std::vector<std::unique_ptr<CategoryTile>> tiles)
    {
        for (std::unique_ptr<CategoryTile>& tile : tiles) {
            CategoryTile* raw = tile.release();
            addChild(std::unique_ptr<View>(raw));
            m_tiles.push_back(raw);
        }
    }

protected:
    SizeF sizeHint() const override
    {
        // Laid out at the parent's width; the height follows the rows.
        return {100, double(m_rows) * 80};
    }

    void layout() override
    {
        const double width = geometry().width;
        const double tileWidth = m_tiles.empty() ? 1 : m_tiles.front()->sizeHint().width;
        const size_t perRow = std::max<size_t>(1, size_t(width / tileWidth));
        m_rows = (m_tiles.size() + perRow - 1) / perRow;
        for (size_t i = 0; i < m_tiles.size(); ++i) {
            const SizeF size = m_tiles[i]->sizeHint();
            const double x = double(i % perRow) * tileWidth;
            const double y = double(i / perRow) * (size.height + 4);
            m_tiles[i]->setGeometry({x, y, size.width, size.height});
        }
        View::layout();
    }

private:
    std::vector<CategoryTile*> m_tiles;
    size_t m_rows = 1;
};

} // namespace

DiscoverPage::DiscoverPage(StoreWindow& store)
    : m_store(store)
{
    m_scroll = addChild<ScrollView>();
    m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    m_content = m_scroll->setContent<Column>();
    m_content->setMargins(Margins{0, 10, 0, 24});
    m_content->setSpacing(2);

    m_empty = addChild<Label>(tr("The software sources describe no applications yet."));
    m_empty->setColor(ColorId::DisabledText);
    m_empty->setWrap(true);
    m_empty->setTextAlignment(Label::TextAlignment::Center);
    m_empty->setLayoutHints({.fillWidth = true, .alignment = Alignment::Center});

    m_subscriptions.push_back(m_store.catalog().changed.connect([this] {
        m_dirty = true;
        requestLayout();
    }));
    refresh();
}

void DiscoverPage::refresh()
{
    // Everything under the headings is rebuilt; the headings with it, so
    // the sections appear only when they carry something.
    for (View* view : m_dynamic)
        delete m_content->takeChild(view).release();
    m_dynamic.clear();
    m_empty->setVisible(false);

    Catalog& catalog = m_store.catalog();
    const std::vector<std::shared_ptr<const AppRecord>> featured = catalog.featured();
    if (!featured.empty()) {
        auto* heading = m_content->addChild<SectionHeading>(tr("Featured"));
        m_dynamic.push_back(heading);
        for (const std::shared_ptr<const AppRecord>& record : featured) {
            AppListRow* row = m_content->addChild<AppListRow>(m_store);
            row->setLayoutHints({.fillWidth = true, .preferredHeight = 58});
            row->setRecord(record->id);
            row->onOpened = [this](const std::string& id) { m_store.showRecord(id); };
            m_dynamic.push_back(row);
        }
    }

    struct Category
    {
        const char* section;
        const char* icon;
        const char* name;
    };
    static const Category categories[] = {
            {"category-game", "applications-games", titanium::i18n::trNoop("Games")},
            {"category-development", "applications-development", titanium::i18n::trNoop("Development")},
            {"category-graphics", "applications-graphics", titanium::i18n::trNoop("Graphics")},
            {"category-audiovideo", "applications-multimedia", titanium::i18n::trNoop("Multimedia")},
            {"category-network", "applications-internet", titanium::i18n::trNoop("Internet")},
            {"category-office", "applications-office", titanium::i18n::trNoop("Productivity")},
            {"category-science", "applications-science", titanium::i18n::trNoop("Education")},
            {"category-utility", "applications-utilities", titanium::i18n::trNoop("Utilities")},
    };
    auto* categoriesHeading = m_content->addChild<SectionHeading>(tr("Categories"));
    m_dynamic.push_back(categoriesHeading);
    std::vector<std::unique_ptr<CategoryTile>> tiles;
    for (const Category& category : categories) {
        const std::string section = category.section;
        tiles.push_back(std::make_unique<CategoryTile>(category.icon, tr(category.name),
                                                       [this, section] { m_store.showSection(section); }));
    }
    auto* grid = m_content->addChild<CategoryGrid>(std::move(tiles));
    grid->setLayoutHints({.fillWidth = true, .preferredHeight = -1});
    m_dynamic.push_back(grid);

    // Nothing at all: the sources carry no metadata, and only what is
    // installed answers elsewhere in the store.
    if (catalog.records().empty() && catalog.installedApplications().empty())
        m_empty->setVisible(true);
}

void DiscoverPage::layout()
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

void DiscoverPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), Theme::current().background);
}

} // namespace store
