// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <gtest/gtest.h>

#include <string_view>

#include "engine_install.h"
#include "ae_android_editor_abi.h"

TEST(AndroidAbiContractTest, EntryPointSymbolMatchesEngineInstallContract) {
    EXPECT_EQ(std::string_view(AE_ANDROID_EDITOR_ENTRY_SYMBOL), AE::Pack::kEditorAndroidEntryPoint);
    EXPECT_EQ(AE_ANDROID_EDITOR_ABI_VERSION, 2U);
    EXPECT_EQ(std::string_view(AE_ANDROID_EDITOR_ABI_VERSION_SYMBOL), "AeEditorAbiVersion");
    EXPECT_EQ(AE_ANDROID_EDITOR_ABI_VERSION_V1, 1U);
    EXPECT_EQ(std::string_view(AE_ANDROID_EDITOR_ENTRY_SYMBOL_V1), "AeEditorRunAE");
    EXPECT_EQ(std::string_view(AE_ANDROID_EDITOR_ABI_VERSION_SYMBOL_V1), "AeEditorAbiVersionAE");
}
