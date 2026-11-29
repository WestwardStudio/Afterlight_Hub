// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "engine_install.h"

#include <cmath>

#include <system_error>

#include "process_launcher.h"
#include "project_template.h"

namespace AE::Pack {

EngineInstallResult ResolveEngineInstall(const std::filesystem::path& installRoot,
                                               const Core::Version& version) {
    std::error_code error;
    const std::filesystem::path root = std::filesystem::absolute(installRoot, error).lexically_normal();
    if (error) {
        return {"Unable to resolve the engine directory: " + error.message(), std::nullopt};
    }
    const std::filesystem::path editor =
        root / (std::string(kEditorExecutableStem) + std::string(Platform::kExecutableSuffix));
    if (!std::filesystem::is_regular_file(editor, error)) {
        return {"No editor was found in the engine directory " + root.string() + ".", std::nullopt};
    }
    EngineInstall install;
    install.version = version;
    install.root = root;
    install.editorExecutable = editor;
    install.templatesDirectory = root / kProjectTemplatesDirectoryName;
    return {"Found engine " + version.ToString() + ".", std::move(install)};
}

std::vector<std::string> MakeEditorLaunchArguments(const std::filesystem::path& projectFile,
                                                      const std::filesystem::path& registryFile,
                                                      const float uiScale) {
    std::vector<std::string> arguments{std::string(kEditorProjectOption), projectFile.string()};
    if (!registryFile.empty()) {
        arguments.emplace_back(kEditorProjectRegistryOption);
        arguments.push_back(registryFile.string());
    }
    if (uiScale > 0.0F && std::isfinite(uiScale)) {
        arguments.emplace_back(kEditorUiScaleOption);
        arguments.push_back(std::to_string(uiScale));
    }
    return arguments;
}

} // namespace AE::Pack
