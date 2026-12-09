#pragma once
#include "gargantuan/assets/AssetTypes.hpp"
#include <expected>
#include <span>

namespace gargantuan {
	inline constexpr std::size_t MaximumPreparedMeshVertices=65536,MaximumPreparedMeshIndices=196608;
	inline constexpr std::size_t PreparedMeshScratchBytes=8*1024*1024;
	[[nodiscard]] std::size_t GetPreparedMeshBytes(const AssetPreparedMesh &Value);
	[[nodiscard]] std::size_t GetPreparedMeshWorkBytes(const ImportedMesh &Value);
	[[nodiscard]] std::expected<std::shared_ptr<const AssetPreparedMesh>,std::string> CookPreparedMesh(
		const ImportedMesh &Source,const AssetContentId &Content,const AssetCancellationToken &Cancellation={});
	[[nodiscard]] std::expected<std::shared_ptr<const std::vector<std::uint8_t>>,std::string> EncodePreparedMesh(
		const AssetPreparedMesh &Value);
	[[nodiscard]] std::expected<std::shared_ptr<const AssetPreparedMesh>,std::string> DecodePreparedMesh(
		std::span<const std::uint8_t> Bytes,const AssetContentId &EncodedContent,const ImportedMesh &Source,
		const AssetContentId &SourceContent,std::size_t MaximumBytes);
}
