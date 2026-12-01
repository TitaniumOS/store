// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/installedpage.h"

#include "base/i18n.h"
#include "catalog/catalog.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

InstalledPage::InstalledPage(StoreWindow& store)
    : ListPage(store, tr("Nothing is installed yet. Applications installed from here, "
                         "the package system or a Flatpak remote appear in this list."))
{
    refresh();
}

void InstalledPage::refresh()
{
    std::vector<std::string> ids;
    for (const std::shared_ptr<const AppRecord>& record : m_store.catalog().installedApplications())
        ids.push_back(record->id);
    setRecords(ids);
}

void InstalledPage::catalogChanged()
{
    refresh();
}

} // namespace store
