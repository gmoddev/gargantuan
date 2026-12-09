// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/terrain/ExteriorHeightSource.hpp"

namespace gargantuan::terrain {
    inline constexpr std::size_t MaximumExteriorHeightArchiveEntries=8192;
    inline constexpr std::size_t ExteriorHeightArchiveHeaderBytes=76;
    inline constexpr std::size_t ExteriorHeightArchiveEntryBytes=56;
    inline constexpr std::size_t MaximumExteriorHeightArchiveBytes=ExteriorHeightArchiveHeaderBytes+
        MaximumExteriorHeightArchiveEntries*ExteriorHeightArchiveEntryBytes;
    inline constexpr std::size_t ExteriorHeightPatchBytes=36+ExteriorHeightNodeCount*12+ExteriorHeightCellCount;
    struct ExteriorHeightArchiveEntry {
        ExteriorHeightKey Key;
        AssetContentId Digest;
        std::uint32_t ByteCount{ExteriorHeightPatchBytes};
        bool operator==(const ExteriorHeightArchiveEntry&)const=default;
    };
    struct ExteriorHeightArchive {
        AssetContentId CanonicalBinding,DefinitionBinding;
        std::vector<ExteriorHeightArchiveEntry>Entries;
        [[nodiscard]] std::size_t GetClosureBytes()const noexcept;
        [[nodiscard]] std::size_t GetResidentBytes()const noexcept;
    };
    // This metadata identity excludes the final manifest digest to avoid a
    // content-addressing cycle. The runtime VisualBinding includes that digest.
    [[nodiscard]] std::expected<AssetContentId,ExteriorHeightError>BindExteriorHeightArchive(
        AssetContentId CanonicalBinding,GridSpec Grid,const ExteriorHeightDefinition&Definition);
    [[nodiscard]] std::expected<std::vector<std::uint8_t>,ExteriorHeightError>EncodeExteriorHeightArchive(
        const ExteriorHeightArchive&Archive);
    [[nodiscard]] std::expected<ExteriorHeightArchive,ExteriorHeightError>DecodeExteriorHeightArchive(
        std::span<const std::uint8_t>Bytes,AssetContentId CanonicalBinding,GridSpec Grid,
        const ExteriorHeightDefinition&Definition,std::stop_token Stop={});
    // GHP1 contains numerical data and key only. No epoch, generation, override
    // digest or runtime VisualBinding is persisted. Native retrieval reframes it.
    [[nodiscard]] std::expected<std::vector<std::uint8_t>,ExteriorHeightError>EncodeExteriorHeightPatch(
        ExteriorHeightKey Key,const ExteriorHeightPayload&Payload);
    [[nodiscard]] std::expected<ExteriorHeightPayload,ExteriorHeightError>DecodeExteriorHeightPatch(
        std::span<const std::uint8_t>Bytes,ExteriorHeightKey Key,const ExteriorHeightDefinition&Definition,
        GridSpec Grid,std::stop_token Stop={});
}
