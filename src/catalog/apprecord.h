// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace store {

// One application as the catalog presents it, whatever its sources carry.
// The record is plain data, copied freely between threads; the catalog
// builds it and the pages read it.
struct AppRecord
{
    // The AppStream component id (org.example.App) where there is one, the
    // desktop entry id where only a desktop entry is known, the package
    // name where only a package is known.
    std::string id;
    // The desktop entry that launches the installed application, where one
    // is known; Flatpak exports their own.
    std::string desktopId;
    std::string name;
    std::string summary;
    // Paragraphs, AppStream markup reduced to text with blank-line breaks.
    std::string description;
    std::string developer;
    std::string license;
    std::string homepage;
    // An icon theme name, or a file path the catalog can read.
    std::string icon;
    std::vector<std::string> screenshots;
    // AppStream's main categories: Game, Development, Graphics, AudioVideo...
    std::vector<std::string> categories;
    std::vector<std::string> keywords;

    // The application as a Debian package: what the native installation
    // would install, or what is installed.
    struct Native
    {
        // PackageKit's id: "name;version;arch;repository".
        std::string packageId;
        std::string packageName;
        std::string version;
        std::string repository;
        uint64_t installedSize = 0;
    };
    std::optional<Native> native;
    bool nativeInstalled = false;
    // The installed version, where the package system answered one.
    std::string installedVersion;
    // The newest version the native sources carry, where they answered.
    std::string nativeCandidateVersion;
    // A newer native candidate is installed-available.
    bool nativeUpdate = false;

    // The application as a Flatpak: one per remote that carries it.
    struct Flatpak
    {
        std::string remote;
        // The ref: app/org.example.App/x86_64/stable.
        std::string ref;
        std::string branch;
        // The installation the remote belongs to: the system's by default.
        bool system = true;
    };
    std::vector<Flatpak> flatpaks;
    // The installed ref, if the application is installed as a Flatpak.
    std::string installedFlatpakRef;
    bool installedFlatpakSystem = true;
    std::string installedFlatpakBranch;
    // A newer Flatpak branch build is available.
    bool flatpakUpdate = false;

    bool installed() const { return nativeInstalled || !installedFlatpakRef.empty(); }
    bool updateAvailable() const { return nativeUpdate || flatpakUpdate; }
    // The application is available from more than one distinct source kind.
    bool multiSource() const { return native.has_value() && !flatpaks.empty(); }
};

// The store's software sources, as the sources page lists them.
struct SoftwareSource
{
    // flatpak-<remote> for Flatpak remotes, the repository id for native
    // repositories.
    std::string id;
    std::string name;
    std::string detail;
    bool enabled = true;
    // Flatpak remotes only: which installation they belong to.
    bool flatpak = false;
    bool system = true;
};

} // namespace store
