// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/categorypage.h"

#include "base/i18n.h"
#include "catalog/catalog.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

namespace {

// The category's name as the page's title says it.
std::string categoryTitle(const std::string& category)
{
    if (category == "Game")
        return tr("Games");
    if (category == "Development")
        return tr("Development");
    if (category == "Graphics")
        return tr("Graphics");
    if (category == "AudioVideo")
        return tr("Multimedia");
    if (category == "Network")
        return tr("Internet");
    if (category == "Office")
        return tr("Productivity");
    if (category == "Science")
        return tr("Education");
    if (category == "Utility")
        return tr("Utilities");
    return category;
}

} // namespace

CategoryPage::CategoryPage(StoreWindow& store)
    : ListPage(store, tr("No applications here."))
{
}

void CategoryPage::setCategory(const std::string& category)
{
    m_category = category;
    m_searching = false;
    m_search.clear();
    m_title = categoryTitle(category);
    refresh();
}

void CategoryPage::setSearch(const std::string& terms)
{
    m_search = terms;
    m_searching = true;
    m_title = titanium::i18n::format(tr("Results for “{terms}”"), {{"terms", terms}});
    refresh();
}

void CategoryPage::refresh()
{
    std::vector<std::string> ids;
    if (m_searching) {
        for (const std::shared_ptr<const AppRecord>& record : m_store.catalog().search(m_search))
            ids.push_back(record->id);
    } else {
        for (const std::shared_ptr<const AppRecord>& record : m_store.catalog().ofCategory(m_category))
            ids.push_back(record->id);
    }
    setRecords(ids);
}

void CategoryPage::catalogChanged()
{
    refresh();
}

} // namespace store
