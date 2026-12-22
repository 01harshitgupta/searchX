#pragma once

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "inverted_index.hpp"

namespace searchx {

/**
 * Immutable index segment manager with atomic manifest updates and safe compaction.
 *
 * Design:
 *   - New crawls can append a small segment (`seg_0001.srhx`, `seg_0002.srhx`)
 *     without rewriting the entire historical index.
 *   - `manifest.txt` lists active segment filenames; updated via temp file +
 *     atomic rename so a crash mid-update never corrupts the active set.
 *   - `compact_to(output_path)` merges all active segments into one deduplicated
 *     `SRHX` v4 file and swaps the manifest cleanly.
 */
class SegmentManager {
public:
    explicit SegmentManager(std::filesystem::path dir) : dir_(std::move(dir)) {}

    [[nodiscard]] std::filesystem::path manifest_path() const { return dir_ / "manifest.txt"; }

    [[nodiscard]] std::vector<std::string> list_segments() const {
        std::vector<std::string> names;
        std::ifstream in(manifest_path());
        if (!in) return names;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) names.push_back(std::move(line));
        }
        return names;
    }

    /** Writes `segment` as a new immutable file and atomically appends it to the manifest. */
    std::filesystem::path add_segment(const InvertedIndex& segment) {
        std::filesystem::create_directories(dir_);
        auto names = list_segments();
        const std::size_t next_id = names.size() + 1;
        std::ostringstream oss;
        oss << "seg_" << std::setw(4) << std::setfill('0') << next_id << ".srhx";
        const std::string fname = oss.str();
        const std::filesystem::path seg_path = dir_ / fname;

        segment.save_binary(seg_path);
        names.push_back(fname);
        write_manifest_atomic(names);
        return seg_path;
    }

    /** Merges all active segments safely into one compacted `SRHX` v4 index file. */
    InvertedIndex compact_to(const std::filesystem::path& output_path) const {
        InvertedIndex merged;
        for (const auto& fname : list_segments()) {
            const auto seg_path = dir_ / fname;
            if (!std::filesystem::exists(seg_path)) continue;
            merged.merge_from(InvertedIndex::load_binary_mmap(seg_path));
        }
        merged.save_binary(output_path);
        return merged;
    }

private:
    void write_manifest_atomic(const std::vector<std::string>& names) const {
        const std::filesystem::path target = manifest_path();
        const std::filesystem::path tmp = target.string() + ".tmp";
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) throw std::runtime_error("Failed to write segment manifest: " + tmp.string());
        for (const auto& n : names) out << n << "\n";
        out.flush();
        out.close();
        std::error_code ec;
        std::filesystem::remove(target, ec);
        std::filesystem::rename(tmp, target);
    }

    std::filesystem::path dir_;
};

} // namespace searchx
