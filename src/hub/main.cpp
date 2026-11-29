// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "application_runtime.h"
#include "engine_install.h"
#include "engine_library.h"
#include "engine_release_feed.h"
#include "hub_project_opener.h"
#include "hub_setup.h"
#include "hub_window.h"
#include "project_template.h"
#include "launcher_window.h"
#include "process_launcher.h"
#include <iterator>
#include "project_list.h"
#include "project_registry.h"

namespace {

inline constexpr std::uint32_t kHubWindowWidth = 1200U;
inline constexpr std::uint32_t kHubWindowHeight = 760U;
inline constexpr int kInvalidCommandLineExitCode = 2;
inline constexpr int kStartupFailedExitCode = AE::LauncherUI::kLauncherStartupFailedExitCode;

inline constexpr std::string_view kFramesOption = "--frames";
inline constexpr std::string_view kScreenshotOption = "--screenshot";
inline constexpr std::string_view kEngineRootOption = "--engine-root";
inline constexpr std::string_view kSettingsOption = "--settings";
inline constexpr std::string_view kPageOption = "--page";
/// Installs an engine package (with its checksum file beside it) without opening the window.
inline constexpr std::string_view kInstallPackageOption = "--install-package";
/// Prints the Hub's version and exits; release tooling checks it against the hub-v tag.
inline constexpr std::string_view kVersionOption = "--version";

struct PageChoice final {
    std::string_view word;
    AE::Hub::HubPage page;
};
inline constexpr std::array<PageChoice, 4U> kPageChoices{{
    {"projects", AE::Hub::HubPage::Projects},
    {"new-project", AE::Hub::HubPage::NewProject},
    {"engines", AE::Hub::HubPage::Engines},
    {"settings", AE::Hub::HubPage::Settings},
}};

struct HubLaunchOptions final {
    std::optional<int> frameLimit;
    std::filesystem::path screenshot;
    std::filesystem::path engineRoot;
    std::filesystem::path registryFile;
    std::filesystem::path settingsFile;
    AE::Hub::HubPage page = AE::Hub::HubPage::Projects;
    std::filesystem::path installPackage;
    /// A project file named on the command line (opening a .aeproject from the file manager).
    std::filesystem::path projectFile;
    bool printVersion = false;
    std::optional<std::string> error;
};

[[nodiscard]] HubLaunchOptions ParseOptions(const int argc, char** argv) {
    HubLaunchOptions options;
    const auto takeValue = [&](int& index, const std::string_view option, std::filesystem::path& out) {
        if (index + 1 >= argc || std::string_view{argv[index + 1]}.starts_with("--")) {
            options.error = std::string(option) + " requires a value";
            return false;
        }
        out = argv[++index];
        return true;
    };
    for (int index = 1; index < argc && !options.error.has_value(); ++index) {
        const std::string_view argument{argv[index]};
        if (argument == kFramesOption) {
            std::filesystem::path value;
            if (!takeValue(index, kFramesOption, value)) {
                break;
            }
            const std::string text = value.string();
            int frames = 0;
            const auto [end, parseError] = std::from_chars(text.data(), text.data() + text.size(), frames);
            if (parseError != std::errc{} || end != text.data() + text.size() || frames < 1) {
                options.error = std::string(kFramesOption) + " requires a positive whole number";
                break;
            }
            options.frameLimit = frames;
        } else if (argument == kScreenshotOption) {
            static_cast<void>(takeValue(index, kScreenshotOption, options.screenshot));
        } else if (argument == kEngineRootOption) {
            static_cast<void>(takeValue(index, kEngineRootOption, options.engineRoot));
        } else if (argument == AE::Pack::kEditorProjectRegistryOption) {
            static_cast<void>(takeValue(index, AE::Pack::kEditorProjectRegistryOption, options.registryFile));
        } else if (argument == kPageOption) {
            std::filesystem::path value;
            if (!takeValue(index, kPageOption, value)) {
                break;
            }
            const auto choice = std::find_if(kPageChoices.begin(), kPageChoices.end(),
                                             [&value](const PageChoice& item) { return item.word == value.string(); });
            if (choice == kPageChoices.end()) {
                options.error = std::string(kPageOption) + " must be projects, new-project, engines or settings";
                break;
            }
            options.page = choice->page;
        } else if (argument == kInstallPackageOption) {
            static_cast<void>(takeValue(index, kInstallPackageOption, options.installPackage));
        } else if (argument == kVersionOption) {
            options.printVersion = true;
        } else if (!argument.starts_with("--") &&
                   std::filesystem::path(argument).extension() == AE::Platform::kEditorProjectFileExtension) {
            options.projectFile = std::filesystem::path(argument);
        } else if (argument == kSettingsOption) {
            static_cast<void>(takeValue(index, kSettingsOption, options.settingsFile));
        } else {
            options.error = "unknown option " + std::string(argument);
        }
    }
    return options;
}

/// Installs a package file for offline machines and release checks; returns the process exit code.
[[nodiscard]] int InstallPackage(const std::filesystem::path& package, const std::filesystem::path& enginesRoot) {
    const AE::Online::EngineInstallOutcome outcome = AE::Online::InstallLocalEnginePackage(package, enginesRoot);
    (outcome.installed ? std::cout : std::cerr) << "ae_hub: " << outcome.message << '\n';
    return outcome.installed ? 0 : kStartupFailedExitCode;
}

[[nodiscard]] std::filesystem::path ExecutableDirectory(const char* const argv0) {
    const std::filesystem::path self = AE::Platform::CurrentExecutablePath();
    if (!self.empty()) {
        return self.parent_path();
    }
    std::error_code error;
    const std::filesystem::path executable = std::filesystem::absolute(std::filesystem::path(argv0), error);
    return error ? std::filesystem::current_path(error) : executable.parent_path();
}

} // namespace

/// Starts the Afterlight Hub: lists the user's projects, creates new ones from the engine's templates
/// and opens them in the engine's editor. `--engine-root <dir>` names the engine installation
/// (default: the Hub's own directory). `--project-registry <file>` and `--settings <file>` keep an
/// isolated run away from the user's own lists. `--page <projects|new-project|engines|settings>` chooses the
/// first page. `--frames <n>` and `--screenshot <png>` bound a run for automation.
/// `--install-package <file>` installs an engine package file (checksum beside it) and exits.
int main(const int argc, char** argv) {
    const HubLaunchOptions options = ParseOptions(argc, argv);
    if (options.error.has_value() || options.printVersion || !options.installPackage.empty()) {
        AE::Platform::AttachParentConsoleForCli();
    }
    if (options.error.has_value()) {
        std::cerr << "ae_hub: " << *options.error << '\n';
        return kInvalidCommandLineExitCode;
    }
    if (options.printVersion) {
        std::cout << AE::Online::kHubVersion.ToString() << '\n';
        return 0;
    }
    const std::filesystem::path executableDirectory = ExecutableDirectory(argv[0]);

    AE::Hub::HubContext context;
    // An installed Hub carries no engine; a local engine directory (--engine-root or sibling build)
    // supplies its version from engine.json when present, or falls back to kHubVersion.
    const std::filesystem::path localDir = options.engineRoot.empty() ? executableDirectory : options.engineRoot;
    const std::optional<AE::Online::EngineManifest> localManifest = AE::Online::ReadEngineManifest(localDir);
    const AE::Core::Version localVersion =
        localManifest.has_value() ? localManifest->version : AE::Online::kHubVersion;
    const AE::Pack::EngineInstallResult local = AE::Pack::ResolveEngineInstall(localDir, localVersion);
    if (local.IsFound()) {
        context.localEngine = *local.install;
    } else if (!options.engineRoot.empty()) {
        std::cerr << "ae_hub: " << local.message << '\n';
        return kStartupFailedExitCode;
    }
    context.templatesDirectory = executableDirectory / AE::Pack::kProjectTemplatesDirectoryName;
    context.registryOverridden = !options.registryFile.empty();
    if (context.registryOverridden) {
        context.registryFile = options.registryFile;
    } else {
        std::string registryError;
        const std::optional<std::filesystem::path> registry = AE::Pack::DefaultProjectRegistryFile(&registryError);
        if (!registry.has_value()) {
            std::cerr << "ae_hub: " << registryError << '\n';
            return kStartupFailedExitCode;
        }
        context.registryFile = *registry;
    }
    context.settingsFile = options.settingsFile.empty()
                               ? context.registryFile.parent_path() / AE::Pack::kLauncherSettingsFileName
                               : options.settingsFile;
    // Downloaded engines sit beside the lists, so an isolated run stays isolated.
    context.enginesRoot = context.registryFile.parent_path() / AE::Online::kEnginesDirectoryName;
    context.feed = AE::Online::LoadEngineFeedSource(executableDirectory / AE::Online::kEngineFeedFileName);

    if (!options.installPackage.empty()) {
        return InstallPackage(options.installPackage, context.enginesRoot);
    }

    // Opening a project file goes straight to its engine; the window only appears when it cannot.
    std::string openMessage;
    if (!options.projectFile.empty()) {
        std::optional<AE::Online::InstalledEngine> localEngine;
        if (context.localEngine.has_value()) {
            localEngine = AE::Online::InstalledEngine{*context.localEngine, AE::Online::EngineChannel::Stable, true};
        }
        const AE::Hub::ProjectOpenResult opened = AE::Hub::OpenProjectInEngine(
            std::filesystem::absolute(options.projectFile),
            AE::Online::ListInstalledEngines(context.enginesRoot, localEngine), context.registryFile,
            context.registryOverridden ? context.registryFile : std::filesystem::path{});
        if (opened.launched) {
            return 0;
        }
        openMessage = opened.message;
    }

    AE::LauncherUI::LauncherWindowDesc window;
    window.title = std::string(AE::Hub::kHubWindowTitle);
    window.width = kHubWindowWidth;
    window.height = kHubWindowHeight;
    window.prismAssetsDirectory = executableDirectory / AE::LauncherUI::kPrismAssetsDirectoryName;
    window.logFile = context.registryFile.parent_path() / AE::Hub::kHubLogFileName;
    window.commandLine = std::vector<std::string>(argv + 1, argv + argc);
    window.frameLimit = options.frameLimit;
    window.screenshot = options.screenshot;

    AE::Hub::HubWindow hub(std::move(context));
    return AE::LauncherUI::RunLauncherWindow(
        window,
        [&hub, &options, &openMessage] {
            prism::Ref<prism::Widget> root = hub.Build();
            hub.ShowPage(options.page);
            if (!openMessage.empty()) {
                hub.ShowMessage(openMessage, true);
            }
            return root;
        },
        [&hub] { hub.Tick(); });
}
