// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/appstreamsource.h"

#include <appstream.h>
#include <glib.h>

#include "catalog/descriptiontext.h"

#include "base/logging.h"
#include "base/thread_pool.h"

using namespace titanium::base;

namespace store {

static LogCategory& storeLog()
{
    static LogCategory category("store");
    return category;
}

namespace {

// The icon the page should show: a file the metadata names is exact, a
// theme name is resolved by the icon theme, a remote URL is fetched
// lazily by the page's image loading. Prefers the largest local one.
std::string bestIcon(AsComponent* component)
{
    GPtrArray* icons = as_component_get_icons(component);
    std::string cached;
    std::string stock;
    std::string remote;
    guint bestWidth = 0;
    for (guint i = 0; icons && i < icons->len; ++i) {
        AsIcon* icon = AS_ICON(g_ptr_array_index(icons, i));
        const AsIconKind kind = as_icon_get_kind(icon);
        const guint width = as_icon_get_width(icon);
        if (kind == AS_ICON_KIND_LOCAL || kind == AS_ICON_KIND_CACHED) {
            const gchar* file = as_icon_get_filename(icon);
            if (file && *file && width >= bestWidth) {
                bestWidth = width;
                cached = file;
            }
            if (cached.empty()) {
                const gchar* name = as_icon_get_name(icon);
                if (name && *name)
                    cached = name;
            }
        } else if (kind == AS_ICON_KIND_STOCK) {
            const gchar* name = as_icon_get_name(icon);
            if (name && *name && stock.empty())
                stock = name;
        } else if (kind == AS_ICON_KIND_REMOTE) {
            const gchar* url = as_icon_get_url(icon);
            if (url && *url && remote.empty())
                remote = url;
        }
    }
    if (!cached.empty())
        return cached;
    if (!stock.empty())
        return stock;
    return remote;
}

std::vector<std::string> screenshotsOf(AsComponent* component)
{
    std::vector<std::string> screenshots;
    GPtrArray* all = as_component_get_screenshots_all(component);
    for (guint i = 0; all && i < all->len && screenshots.size() < 8; ++i) {
        AsScreenshot* screenshot = AS_SCREENSHOT(g_ptr_array_index(all, i));
        GPtrArray* images = as_screenshot_get_images_all(screenshot);
        // The plain http URL of the largest image; the page loads them
        // lazily and only when they come into view.
        std::string best;
        guint bestArea = 0;
        for (guint j = 0; images && j < images->len; ++j) {
            AsImage* image = AS_IMAGE(g_ptr_array_index(images, j));
            if (as_image_get_kind(image) == AS_IMAGE_KIND_SOURCE)
                continue;
            const gchar* url = as_image_get_url(image);
            // A screenshot image need not carry a URL; a missing one is not
            // a candidate, and assigning it would pass null to std::string.
            if (!url || !*url)
                continue;
            const guint area = as_image_get_width(image) * as_image_get_height(image);
            if (area >= bestArea) {
                bestArea = area;
                best = url;
            }
        }
        if (!best.empty())
            screenshots.push_back(std::move(best));
    }
    return screenshots;
}

std::vector<AppStreamComponent> readComponents()
{
    std::vector<AppStreamComponent> result;
    g_autoptr(AsPool) pool = as_pool_new();
    g_autoptr(GError) error = nullptr;
    // Loads every source the system acquired its metadata for. Nothing is
    // downloaded here.
    if (!as_pool_load(pool, nullptr, &error)) {
        CF_WARNING(storeLog()) << "AppStream pool load failed: " << (error ? error->message : "?");
        return result;
    }
    // The box is owned by this reader (as_pool_get_components transfers
    // it) and released when the function leaves.
    g_autoptr(AsComponentBox) components = as_pool_get_components(pool);
    const guint count = as_component_box_len(components);
    result.reserve(count);
    for (guint i = 0; i < count; ++i) {
        AsComponent* component = as_component_box_index(components, i);
        if (!component)
            continue;
        const AsComponentKind kind = as_component_get_kind(component);
        if (kind != AS_COMPONENT_KIND_DESKTOP_APP && kind != AS_COMPONENT_KIND_WEB_APP)
            continue;
        // What cannot be shown is not listed.
        const gchar* name = as_component_get_name(component);
        if (!name || !*name)
            continue;
        // An identifier is what the catalog joins and opens by; a component
        // without one can be neither, and assigning it would pass null to
        // std::string.
        const gchar* id = as_component_get_id(component);
        if (!id || !*id)
            continue;
        AppStreamComponent entry;
        entry.id = id;
        entry.name = name;
        entry.summary = as_component_get_summary(component) ? as_component_get_summary(component) : "";
        entry.description = descriptionText(as_component_get_description(component));
        if (AsDeveloper* developer = as_component_get_developer(component)) {
            const gchar* developerName = as_developer_get_name(developer);
            if (developerName && *developerName)
                entry.developer = developerName;
        }
        if (entry.developer.empty()) {
            const gchar* group = as_component_get_project_group(component);
            if (group && *group)
                entry.developer = group;
        }
        const gchar* license = as_component_get_project_license(component);
        if (license && *license)
            entry.license = license;
        const gchar* homepage = as_component_get_url(component, AS_URL_KIND_HOMEPAGE);
        if (homepage && *homepage)
            entry.homepage = homepage;
        entry.icon = bestIcon(component);
        entry.screenshots = screenshotsOf(component);

        GPtrArray* categories = as_component_get_categories(component);
        for (guint j = 0; categories && j < categories->len; ++j) {
            if (const char* category = static_cast<const char*>(g_ptr_array_index(categories, j)))
                entry.categories.push_back(category);
        }
        GPtrArray* keywords = as_component_get_keywords(component);
        for (guint j = 0; keywords && j < keywords->len; ++j) {
            if (const char* keyword = static_cast<const char*>(g_ptr_array_index(keywords, j)))
                entry.keywords.push_back(keyword);
        }

        gchar** pkgnames = as_component_get_pkgnames(component);
        for (guint j = 0; pkgnames && pkgnames[j]; ++j)
            if (*pkgnames[j])
                entry.pkgnames.push_back(pkgnames[j]);

        GPtrArray* bundles = as_component_get_bundles(component);
        for (guint j = 0; bundles && j < bundles->len; ++j) {
            AsBundle* bundle = AS_BUNDLE(g_ptr_array_index(bundles, j));
            if (as_bundle_get_kind(bundle) == AS_BUNDLE_KIND_FLATPAK) {
                const gchar* id = as_bundle_get_id(bundle);
                if (id && *id)
                    entry.flatpakRefs.push_back(id);
            }
        }
        result.push_back(std::move(entry));
    }
    return result;
}

} // namespace

AppStreamSource::AppStreamSource(EventLoop* loop)
    : m_loop(loop)
{
}

void AppStreamSource::load()
{
    if (m_started)
        return;
    m_started = true;
    // The pool loads what the system already acquired; on a worker thread,
    // because a full catalog is tens of megabytes to read and index.
    m_job = ThreadPool::global().run(
            [] {
                return readComponents();
            },
            [this](std::vector<AppStreamComponent> components) {
                if (components.empty())
                    m_error = "no application metadata";
                m_components = std::move(components);
                m_loaded = true;
                ready.emit();
            });
}

} // namespace store
