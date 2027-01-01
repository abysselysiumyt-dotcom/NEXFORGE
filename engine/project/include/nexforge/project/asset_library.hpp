// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"
#include "nexforge/core/unique_id.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string_view>

// The format is described in docs/project-format.md.
namespace nf::project {

inline constexpr std::string_view asset_file_extension = ".nfasset";
/// Works like scene::scene_format_version.
inline constexpr int asset_format_version = 1;

/// Whether NEXFORGE can import a file as a model, judged by its name.
[[nodiscard]] bool is_model_file(const std::filesystem::path& path);
/// The same for a picture.
[[nodiscard]] bool is_picture_file(const std::filesystem::path& path);

/// The same for a material made of nodes.
[[nodiscard]] bool is_material_file(const std::filesystem::path& path);
/// The same for an effect of particles.
[[nodiscard]] bool is_effect_file(const std::filesystem::path& path);

/// Knows which file has which AssetId, so that scenes still find files that were moved or
/// renamed.
///
/// The ID of rock.glb is in rock.glb.nfasset next to it. If somebody moves only the model,
/// it is recognised by its contents.
class AssetLibrary {
  public:
    /// Looks through a project's folder.
    explicit AssetLibrary(const std::filesystem::path& folder);

    /// Looks again, for changes that were made outside of NEXFORGE.
    void scan();

    /// Where the file is now. Nothing if it is gone.
    [[nodiscard]] std::optional<std::filesystem::path> find(AssetId id) const;
    /// The ID of a file in the project. Gives it one if it has none yet.
    [[nodiscard]] Result<AssetId> id_of(const std::filesystem::path& file);

    /// All pictures in the project as of the last scan(), whether they have an ID or not.
    [[nodiscard]] const std::set<std::filesystem::path>& pictures() const { return pictures_; }

    /// The same for materials.
    [[nodiscard]] const std::set<std::filesystem::path>& materials() const { return materials_; }

    /// Copies a file into a folder of the project, or into "assets" if it is empty. Adds a number
    /// to the name if it is taken. Returns the copy.
    [[nodiscard]] Result<std::filesystem::path> import(const std::filesystem::path& file,
                                                       const std::filesystem::path& folder = {});

  private:
    /// Tells contents apart. Not safe against somebody who wants two files to look the same,
    /// who could then only swap two of their own models.
    struct Fingerprint {
        std::uint64_t size = 0;
        std::uint64_t hash = 0;
        friend bool operator==(const Fingerprint&, const Fingerprint&) = default;
    };
    struct Record {
        AssetId id;
        Fingerprint contents;
    };
    /// Says whether a file has changed, without reading it.
    struct Stamp {
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time;
        friend bool operator==(const Stamp&, const Stamp&) = default;
    };

    [[nodiscard]] static std::filesystem::path record_path(const std::filesystem::path& file);
    [[nodiscard]] static Result<Record> read_record(const std::filesystem::path& path);
    [[nodiscard]] static Status write_record(const std::filesystem::path& file,
                                             const Record& record);
    [[nodiscard]] static std::optional<Stamp> stamp_of(const std::filesystem::path& file);
    /// Reads the file, unless it did so before and the file has not changed since.
    [[nodiscard]] Result<Fingerprint> fingerprint(const std::filesystem::path& file);
    void reconnect(const std::map<std::filesystem::path, Record>& lost,
                   const std::set<std::filesystem::path>& unknown);

    std::filesystem::path folder_;
    std::map<AssetId, std::filesystem::path> files_;
    std::set<std::filesystem::path> pictures_;
    std::set<std::filesystem::path> materials_;
    std::map<std::filesystem::path, std::pair<Stamp, Fingerprint>> fingerprints_;
    std::set<std::filesystem::path> reported_; ///< Damaged records, so as to warn only once.
};

} // namespace nf::project
