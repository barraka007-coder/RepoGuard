#pragma once
#include <cstddef>

namespace rg::limits {
// Capacity ceilings, not reservations. Scan one repository at a time; hash files
// in chunks and retain text only for the file currently being inspected.
inline constexpr std::size_t repositories = 10000;
inline constexpr std::size_t files = 1000000;
inline constexpr std::size_t findings = 1000000;
inline constexpr std::size_t entries = 10000000;
inline constexpr std::size_t directory_depth = 256;
inline constexpr std::size_t text_bytes = 16 * 1024 * 1024;
inline constexpr std::size_t state_bytes = 512 * 1024 * 1024;
inline constexpr std::size_t configuration_fields = 250000;
inline constexpr std::size_t agent_scopes = 512;
inline constexpr std::size_t remote_response_bytes = 4 * 1024 * 1024;
inline constexpr std::size_t remote_tree_bytes = 64 * 1024 * 1024;
inline constexpr std::size_t remote_tree_entries = 500000;
inline constexpr std::size_t remote_trees = 4096;
inline constexpr std::size_t remote_blobs = 10000;
inline constexpr std::size_t remote_transfer_bytes = 512 * 1024 * 1024;
inline constexpr std::size_t api_json_nodes = 4000000;
}
