// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>

#include "pages/listpage.h"

namespace store {

namespace ui = titanium::ui;

// The page of one category, and the page the search field answers with:
// a ranked list of the records that carry what was asked for.
class CategoryPage : public ListPage
{
public:
    explicit CategoryPage(StoreWindow& store);

    // One AppStream main category, or empty for none chosen yet.
    void setCategory(const std::string& category);
    // The search field's terms; the rows answer ranked.
    void setSearch(const std::string& terms);

    // What the window's title says while this page shows.
    const std::string& title() const { return m_title; }

protected:
    void layout() override;
    void catalogChanged() override;

private:
    void refresh();

    std::string m_category;
    std::string m_search;
    std::string m_title;
    bool m_searching = false;
};

} // namespace store
