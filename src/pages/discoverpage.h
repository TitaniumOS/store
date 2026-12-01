// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "pages/listpage.h"

namespace store {

// The landing page: the curated applications of the featured list, the
// essential ones the desktop ships beside them, and the category entries.
class DiscoverPage : public ListPage
{
public:
    explicit DiscoverPage(StoreWindow& store);

protected:
    void layout() override;

private:
    void refresh();
};

} // namespace store
