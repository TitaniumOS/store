// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/sideloadpage.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>

#include "base/i18n.h"
#include "operations/operationmanager.h"
#include "ui/button.h"
#include "ui/dialog_window.h"
#include "ui/icon.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

namespace {

// PK_INFO_ENUM as PackageKit 1.3 answers it: the planned actions of a
// simulated transaction beside the progress values older versions
// reported for the same. Both are accepted; both are documented.
constexpr uint32_t kInfoInstalled = 1;
constexpr uint32_t kInfoInstalling = 12;
constexpr uint32_t kInfoRemoving = 13;
constexpr uint32_t kInfoObsoleting = 15;
constexpr uint32_t kInfoInstall = 27;
constexpr uint32_t kInfoRemove = 28;
constexpr uint32_t kInfoObsolete = 29;

bool plannedInstall(uint32_t info)
{
    info &= 0xffff;
    return info == kInfoInstalling || info == kInfoInstall;
}

bool plannedRemoval(uint32_t info)
{
    info &= 0xffff;
    return info == kInfoRemoving || info == kInfoRemove || info == kInfoObsoleting || info == kInfoObsolete;
}

// The last part of a path.
std::string fileName(const std::string& path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// The suffix of a path, lower-cased.
std::string suffix(const std::string& path)
{
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos)
        return {};
    std::string result = path.substr(dot + 1);
    for (char& c : result)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return result;
}

// One fact of the file the page holds, as the details page shows its own.
class FactRow : public View
{
public:
    FactRow(std::string label, std::string value)
    {
        m_label = addChild<Label>(std::move(label));
        m_label->setColor(ColorId::DisabledText);
        m_value = addChild<Label>(std::move(value));
        m_value->setWrap(true);
        m_value->setLayoutHints({.fillWidth = true});
    }

protected:
    SizeF sizeHint() const override
    {
        const SizeF label = m_label->sizeHint();
        const SizeF value = m_value->sizeHint();
        return {100, std::max(label.height, value.height) + 2};
    }

    void layout() override
    {
        const RectF bounds = localRect();
        const double labelWidth = 110;
        const SizeF label = m_label->sizeHint();
        m_label->setGeometry({0, 0, labelWidth, label.height});
        m_value->setGeometry({labelWidth, 0, std::max(0.0, bounds.width - labelWidth),
                              std::max(label.height, bounds.height)});
    }

private:
    Label* m_label = nullptr;
    Label* m_value = nullptr;
};

} // namespace

SideloadPage::SideloadPage(StoreWindow& store)
    : m_store(store)
{
    m_scroll = addChild<ScrollView>();
    m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    m_content = m_scroll->setContent<Column>();
    m_content->setMargins(Margins{0, 10, 0, 24});
    m_content->setSpacing(4);

    m_subscriptions.push_back(m_store.operations().changed.connect([this] { requestLayout(); }));
}

void SideloadPage::clear()
{
    m_path.clear();
    m_kind = Kind::None;
    m_name.clear();
    m_version.clear();
    m_summary.clear();
    m_detail.clear();
    m_wouldInstall.reset();
    m_wouldRemove.reset();
    m_inspected = false;
    m_blocked = false;
    m_error.clear();
    m_warning.clear();
}

void SideloadPage::setPath(const std::string& path)
{
    clear();
    if (path.empty()) {
        for (View* view : m_dynamic)
            delete m_content->takeChild(view).release();
        m_dynamic.clear();
        return;
    }
    m_path = path;
    const std::string extension = suffix(path);
    if (extension == "deb")
        m_kind = Kind::Deb;
    else if (extension == "flatpak")
        m_kind = Kind::FlatpakBundle;
    else if (extension == "flatpakref")
        m_kind = Kind::FlatpakRef;
    else if (extension == "flatpakrepo")
        m_kind = Kind::FlatpakRepo;
    else
        m_kind = Kind::Unknown;

    if (m_kind == Kind::Deb)
        inspectDeb(path);
    else if (m_kind == Kind::FlatpakRef)
        inspectFlatpakref(path);
    refresh();
}

void SideloadPage::inspectDeb(const std::string& path)
{
    // The file's own description first: read from the file, nothing run
    // from it and nothing installed.
    m_detail = tr("Reading the package...");
    m_store.catalog().packageKit().catalog().localDetails(
            {path}, [this, path](const std::vector<titanium::packagekit::Details>& details,
                                 const titanium::packagekit::Transaction::Result&) {
                if (!details.empty()) {
                    const titanium::packagekit::Details& file = details.front();
                    // The package id is "name;version;arch;".
                    const size_t first = file.id.find(';');
                    const size_t second = first == std::string::npos ? std::string::npos
                                                                     : file.id.find(';', first + 1);
                    m_name = first == std::string::npos ? file.id : file.id.substr(0, first);
                    m_version = second == std::string::npos ? std::string()
                                                            : file.id.substr(first + 1, second - first - 1);
                    m_summary = file.summary;
                }
                // Then what installing it would do, without doing it.
                m_detail = tr("Checking what the installation would do...");
                auto simulation = std::make_shared<titanium::packagekit::Operation>();
                m_wouldInstall = std::make_shared<std::vector<std::string>>();
                m_wouldRemove = std::make_shared<std::vector<std::string>>();
                simulation->onPackages = [this](const std::vector<titanium::packagekit::Package>& packages) {
                    if (!m_wouldInstall || !m_wouldRemove)
                        return;
                    for (const titanium::packagekit::Package& package : packages) {
                        if (plannedInstall(package.info))
                            m_wouldInstall->push_back(package.id);
                        else if (plannedRemoval(package.info))
                            m_wouldRemove->push_back(package.id);
                    }
                };
                simulation->onFinished = [this, simulation](const titanium::packagekit::Operation::Result& result) {
                    m_inspected = true;
                    if (!result.success) {
                        m_error = result.error.empty() ? tr("The package could not be read.")
                                                       : result.error;
                    } else {
                        // The Titanium desktop's own components never go
                        // through a local file.
                        for (const std::string& id : *m_wouldRemove) {
                            const std::string name = id.substr(0, id.find(';'));
                            if (name.rfind("titanium-", 0) == 0) {
                                m_blocked = true;
                                m_warning = titanium::i18n::format(
                                        tr("Installing this package would remove {other}, which the "
                                           "Titanium desktop needs. It is not installed from here."),
                                        {{"other", name}});
                                break;
                            }
                        }
                    }
                    m_detail.clear();
                    refresh();
                };
                simulation->simulateInstallFiles({path});
                refresh();
            });
}

void SideloadPage::inspectFlatpakref(const std::string& path)
{
    // A small key-file: Name, Branch, Url among its lines.
    std::ifstream file(path);
    std::string line;
    std::map<std::string, std::string> keys;
    while (std::getline(file, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
            line.pop_back();
        const size_t equals = line.find('=');
        if (equals == std::string::npos)
            continue;
        keys[line.substr(0, equals)] = line.substr(equals + 1);
    }
    m_name = keys.count("Name") ? keys["Name"] : std::string();
    m_version = keys.count("Branch") ? keys["Branch"] : std::string();
    m_detail = keys.count("Url") ? keys["Url"] : std::string();
    m_inspected = true;
}

void SideloadPage::refresh()
{
    for (View* view : m_dynamic)
        delete m_content->takeChild(view).release();
    m_dynamic.clear();

    if (m_kind == Kind::None)
        return;

    // The file's identity.
    Row* header = m_content->addChild<Row>();
    header->setMargins(Margins{8, 6, 8, 10});
    header->setSpacing(14);
    const char* icon = "package-x-generic";
    if (m_kind == Kind::Deb)
        icon = "application-vnd.debian.binary-package";
    else if (m_kind != Kind::Unknown)
        icon = "application-x-flatpak";
    auto* glyph = header->addChild<Icon>(icon, 40);
    (void)glyph;
    Column* identity = header->addChild<Column>();
    identity->setSpacing(1);
    auto* name = identity->addChild<Label>(!m_name.empty() ? m_name
                                                            : fileName(m_path));
    name->setWeight(600);
    name->setFontSize(Theme::current().fontSize() * 1.2);
    if (!m_version.empty()) {
        auto* version = identity->addChild<Label>(m_version);
        version->setColor(ColorId::DisabledText);
    }
    if (!m_summary.empty()) {
        auto* summary = identity->addChild<Label>(m_summary);
        summary->setWrap(true);
        summary->setLayoutHints({.fillWidth = true});
    }
    m_dynamic.push_back(header);

    // The path itself, so the user sees which file this is.
    auto* fileRow = m_content->addChild<FactRow>(tr("File"), m_path);
    fileRow->setLayoutHints({.fillWidth = true, .preferredHeight = -1});
    m_dynamic.push_back(fileRow);

    const auto paragraph = [this](const std::string& text, bool warning = false) {
        auto* label = m_content->addChild<Label>(text);
        label->setWrap(true);
        label->setLayoutHints({.fillWidth = true, .margins = Margins{8, 4, 8, 4}});
        if (warning)
            label->setColor(ColorId::DestructiveAction);
        m_dynamic.push_back(label);
        return label;
    };

    if (!m_detail.empty())
        paragraph(m_detail);

    if (m_kind == Kind::Deb) {
        // A local package file is not a repository package: no signature
        // answers for it. The page says so plainly, and the confirmation
        // is explicit.
        paragraph(tr("This is a package file, not a package from a repository. Nothing vouches "
                     "for it: it is installed as it is, exactly because you chose the file. "
                     "Install it only if you trust where it came from."));
        if (m_inspected && m_error.empty()) {
            if (!m_blocked) {
                if (m_wouldInstall && !m_wouldInstall->empty() && m_wouldInstall->size() > 1)
                    paragraph(titanium::i18n::format(
                            tr("Installing it would install {count} packages in all."),
                            {{"count", std::to_string(m_wouldInstall->size())}}));
                if (m_wouldRemove && !m_wouldRemove->empty())
                    paragraph(titanium::i18n::format(
                            tr("Installing it would remove {count} packages."),
                            {{"count", std::to_string(m_wouldRemove->size())}}));
            }
            if (m_blocked)
                paragraph(m_warning, true);
        }
    } else if (m_kind == Kind::FlatpakRef) {
        paragraph(tr("A Flatpak reference: the repository it names is added if the system does "
                     "not have it, and the application installs from there."));
    } else if (m_kind == Kind::FlatpakBundle) {
        paragraph(tr("A Flatpak bundle file: the application installs from this file, together "
                     "with the runtime it needs if the system does not have it."));
    } else if (m_kind == Kind::FlatpakRepo) {
        paragraph(tr("A Flatpak repository file: the repository is added, and its application "
                     "catalog is downloaded. Nothing installs from it by itself."));
    } else if (m_kind == Kind::Unknown) {
        paragraph(tr("This file is not a package the store knows how to install."));
        return;
    }

    if (!m_error.empty())
        paragraph(m_error, true);

    // The action, when there is one.
    if (m_error.empty() && !m_blocked) {
        Row* actions = m_content->addChild<Row>();
        actions->setMargins(Margins{8, 8, 8, 4});
        actions->setSpacing(8);
        if (m_kind == Kind::FlatpakRepo) {
            auto* add = actions->addChild<Button>(tr("Add repository"));
            add->onClicked = [this] { install(); };
        } else {
            auto* installButton = actions->addChild<Button>(
                    m_kind == Kind::Deb ? tr("Install package") : tr("Install"));
            installButton->onClicked = [this] { install(); };
        }
        m_dynamic.push_back(actions);
    }
}

void SideloadPage::install()
{
    if (m_path.empty())
        return;

    if (m_kind == Kind::FlatpakRepo) {
        // The repository file goes straight to the worker: the system
        // helper asks for its own authorization.
        m_detail = tr("Adding the repository...");
        m_store.flatpak().addRepoFile(m_path, [this](const std::string& error) {
            m_detail.clear();
            if (error.empty()) {
                m_store.flatpak().refreshAppstream(true, [this](const std::string&) {
                    m_store.catalog().refreshInstalled();
                });
                m_error.clear();
            } else {
                m_error = error;
            }
            refresh();
        });
        refresh();
        return;
    }

    // Everything else asks first, in the words of its kind.
    std::string question;
    std::string body;
    if (m_kind == Kind::Deb) {
        question = titanium::i18n::format(tr("Install {name}?"), {{"name", m_name.empty() ? m_path : m_name}});
        body = tr("The package file is installed exactly as it is. It is not checked against "
                  "any repository's signature.");
    } else {
        question = titanium::i18n::format(tr("Install {name}?"),
                                          {{"name", m_name.empty() ? m_path : m_name}});
        body = tr("The application installs from this file.");
    }
    auto* dialog = new ConfirmDialog(m_store.window(), question, body);
    dialog->setConfirmText(tr("Install"));
    dialog->onAccepted = [this] {
        OperationManager::Task task;
        task.name = m_name.empty() ? m_path : m_name;
        task.path = m_path;
        switch (m_kind) {
        case Kind::Deb:
            task.kind = OperationManager::Kind::InstallLocalDeb;
            break;
        case Kind::FlatpakBundle:
            task.kind = OperationManager::Kind::InstallFlatpakBundle;
            break;
        case Kind::FlatpakRef:
            task.kind = OperationManager::Kind::InstallFlatpakRef;
            break;
        default:
            return;
        }
        m_store.operations().enqueue(std::move(task));
    };
    dialog->show();
}

void SideloadPage::layout()
{
    View::layout();
}

void SideloadPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), Theme::current().background);
}

} // namespace store
