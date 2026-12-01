// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <cstdio>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "ui/application.h"
#include "window/storewindow.h"

using namespace titanium;

static constexpr const char* kService = "org.titanium.Store";
static constexpr const char* kPath = "/Store";

static void printHelp(const char* program)
{
    printf("Usage: %s [options] [package file]\n"
           "The Titanium App Store\n"
           "\n"
           "Options:\n"
           "  -h, --help    Displays help on commandline options.\n"
           "\n"
           "A package file -- .deb, .flatpak, .flatpakref or .flatpakrepo --\n"
           "opens in the store for inspection and installation.\n",
           program);
}

int main(int argc, char** argv)
{
    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            printHelp(argv[0]);
            return 0;
        }
        if (argument.size() > 1 && argument[0] == '-') {
            fprintf(stderr, "Unknown option '%s'.\n", argument.c_str());
            return 1;
        }
        files.push_back(argument);
    }

    ui::Application application(argc, argv);
    application.setApplicationId("titanium-store");
    i18n::setDomain("titanium-store");

    // A running instance takes the request, and this process ends.
    base::dbus::Connection* bus = application.sessionBus();
    if (bus && !bus->requestName(kService)) {
        base::dbus::Proxy existing(bus, kService, kPath, kService);
        const std::string token = application.takeActivationToken();
        if (!files.empty())
            existing.call("openFiles", files, token);
        else
            existing.call("activate", token);
        return 0;
    }

    store::StoreWindow window;
    base::dbus::Object object(bus, kPath, kService);
    object.addMethod("activate", [&window](const std::string& token) {
        if (!token.empty())
            window.window()->activate(token);
        else
            window.window()->activate();
    });
    object.addMethod("openFiles", [&window](const std::vector<std::string>& paths,
                                            const std::string& token) {
        window.window()->activate(token);
        window.openFiles(paths);
    });
    if (bus)
        object.publish();

    if (!files.empty())
        window.openFiles(files);
    return application.run();
}
