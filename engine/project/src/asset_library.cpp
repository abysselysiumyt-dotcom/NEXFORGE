// SPDX-License-Identifier: Apache-2.0
#include "nexforge/project/asset_library.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/project/file_actions.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <fstream>
#include <system_error>
#include <vector>

namespace nf::project {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr std::string_view format_name = "nexforge-asset";
constexpr std::uintmax_t max_record_size = 64ULL * 1024;

std::string hex(std::uint64_t number) { return std::format("{:016x}", number); }

std::string lower_extension(const fs::path& path) {
    std::string extension = display_path(path.extension());
    std::ranges::transform(extension, extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension;
}

} // namespace

bool is_model_file(const fs::path& path) {
    const std::string extension = lower_extension(path);
    return extension == ".glb" || extension == ".gltf";
}

bool is_picture_file(const fs::path& path) {
    const std::string extension = lower_extension(path);
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg";
}

bool is_material_file(const fs::path& path) { return lower_extension(path) == ".nfmaterial"; }
bool is_effect_file(const fs::path& path) { return lower_extension(path) == ".nfeffect"; }

AssetLibrary::AssetLibrary(const fs::path& folder) {
    std::error_code error;
    folder_ = fs::absolute(folder, error).lexically_normal();
    scan();
}

fs::path AssetLibrary::record_path(const fs::path& file) {
    fs::path path = file;
    path += fs::path(asset_file_extension);
    return path;
}

Result<AssetLibrary::Record> AssetLibrary::read_record(const fs::path& path) {
    const auto text = read_file(path, max_record_size);
    if (!text) {
        return text.error();
    }
    const Json root = Json::parse(text.value(), nullptr, false);
    const auto text_at = [&root](const char* field) {
        const auto found = root.is_object() ? root.find(field) : root.end();
        return root.is_object() && found != root.end() && found->is_string()
                   ? found->get<std::string>()
                   : std::string();
    };
    const auto wrong = [&path](std::string_view what) {
        return make_error(ErrorCode::InvalidArgument, "{}: {}", display_path(path), what);
    };
    if (text_at("format") != format_name) {
        return wrong("This is not a NEXFORGE asset file, or it is damaged");
    }
    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_unsigned() || *version == 0U) {
        return wrong("Its version should be a positive whole number");
    }
    if (*version > static_cast<unsigned>(asset_format_version)) {
        return wrong("It was made with a newer version of NEXFORGE");
    }
    const auto id = AssetId::parse(text_at("id"));
    const std::string hash = text_at("hash");
    const auto size = root.find("size");
    Record record;
    const auto [end, error] =
        std::from_chars(hash.data(), hash.data() + hash.size(), record.contents.hash, 16);
    if (!id || error != std::errc{} || end != hash.data() + hash.size() || size == root.end() ||
        !size->is_number_unsigned()) {
        return wrong("It has no valid \"id\", \"size\" and \"hash\"");
    }
    record.id = *id;
    record.contents.size = size->get<std::uint64_t>();
    return record;
}

Status AssetLibrary::write_record(const fs::path& file, const Record& record) {
    return write_file_atomic(
        record_path(file),
        std::format("{{\n  \"format\": \"{}\",\n  \"version\": {},\n  \"id\": \"{}\",\n"
                    "  \"size\": {},\n  \"hash\": \"{}\"\n}}\n",
                    format_name, asset_format_version, record.id.to_string(), record.contents.size,
                    hex(record.contents.hash)));
}

std::optional<AssetLibrary::Stamp> AssetLibrary::stamp_of(const fs::path& file) {
    std::error_code error;
    Stamp stamp;
    stamp.size = fs::file_size(file, error);
    if (!error) {
        stamp.time = fs::last_write_time(file, error);
    }
    return error ? std::nullopt : std::optional(stamp);
}

Result<AssetLibrary::Fingerprint> AssetLibrary::fingerprint(const fs::path& file) {
    const auto stamp = stamp_of(file);
    const auto known = fingerprints_.find(file);
    if (stamp && known != fingerprints_.end() && known->second.first == *stamp) {
        return known->second.second;
    }
    std::ifstream stream(file, std::ios::binary);
    if (!stamp || !stream) {
        return make_error(ErrorCode::Io, "Cannot read '{}'", display_path(file));
    }
    // FNV-1a.
    Fingerprint result{0, 0xCBF29CE484222325ULL};
    std::vector<char> block(1U << 20U);
    while (stream) {
        stream.read(block.data(), static_cast<std::streamsize>(block.size()));
        const auto count = static_cast<std::size_t>(stream.gcount());
        result.size += count;
        for (std::size_t i = 0; i < count; ++i) {
            result.hash = (result.hash ^ static_cast<unsigned char>(block[i])) * 0x100000001B3ULL;
        }
    }
    if (stream.bad()) {
        return make_error(ErrorCode::Io, "Cannot read '{}'", display_path(file));
    }
    fingerprints_[file] = {*stamp, result};
    return result;
}

void AssetLibrary::scan() {
    std::set<fs::path> assets;
    pictures_.clear();
    materials_.clear();
    std::set<fs::path> records;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder_, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code ignored;
        const bool hidden = display_path(it->path().filename()).starts_with('.');
        if (it->is_directory(ignored)) {
            if (hidden) { // Such as .git.
                it.disable_recursion_pending();
            }
        } else if (!hidden && (is_model_file(it->path()) || is_picture_file(it->path()) ||
                               is_material_file(it->path()) || is_effect_file(it->path()))) {
            assets.insert(it->path());
            if (is_picture_file(it->path())) {
                pictures_.insert(it->path());
            } else if (is_material_file(it->path())) {
                materials_.insert(it->path());
            }
        } else if (!hidden && it->path().extension() == fs::path(asset_file_extension)) {
            records.insert(it->path());
        }
    }

    const auto previous = std::exchange(files_, {});
    std::map<fs::path, Record> lost;
    std::map<fs::path, Record> found;
    std::set<fs::path> unknown = assets;
    for (const fs::path& path : records) {
        const auto record = read_record(path);
        fs::path file = path;
        file.replace_extension(); // Removes only the last part, ".nfasset".
        if (!record) {
            unknown.erase(file); // Do not overwrite it. Somebody may want to repair it.
            if (reported_.insert(path).second) {
                log::warning("project", "{}", record.error().message);
            }
            continue;
        }
        if (!assets.contains(file)) {
            lost.emplace(path, record.value());
            continue;
        }
        unknown.erase(file);
        const AssetId id = record.value().id;
        found.emplace(file, record.value());
        const auto [entry, is_new] = files_.emplace(id, file);
        if (is_new) {
            continue;
        }
        // Somebody copied a file together with its record. The copy becomes an asset of its
        // own. The original is the one that was there before, if that is known.
        const auto before = previous.find(id);
        fs::path copy = file;
        if (before != previous.end() && before->second == file) {
            std::swap(entry->second, copy);
        }
        const Record renewed{AssetId::generate(), record.value().contents};
        if (const auto written = write_record(copy, renewed); !written) {
            log::warning("project", "{}", written.error().message);
        } else {
            files_.emplace(renewed.id, copy);
        }
    }
    if (!lost.empty() && !unknown.empty()) {
        reconnect(lost, unknown);
    }
    // Remember what the files look like now, to recognise them after a move.
    for (const auto& [id, file] : files_) {
        const auto stamp = stamp_of(file);
        const auto known = fingerprints_.find(file);
        const auto record = found.find(file);
        if (!stamp || record == found.end() ||
            (known != fingerprints_.end() && known->second.first == *stamp)) {
            continue;
        }
        const auto written = stamp_of(record_path(file));
        if (stamp->size == record->second.contents.size && written &&
            stamp->time <= written->time) {
            fingerprints_[file] = {*stamp, record->second.contents};
        } else if (const auto now = fingerprint(file);
                   now && now.value() != record->second.contents) {
            if (const auto saved = write_record(file, {id, now.value()}); !saved) {
                log::warning("project", "{}", saved.error().message);
            }
        }
    }
}

void AssetLibrary::reconnect(const std::map<fs::path, Record>& lost,
                             const std::set<fs::path>& unknown) {
    for (const fs::path& file : unknown) {
        const auto stamp = stamp_of(file);
        for (const auto& [path, record] : lost) {
            if (!stamp || stamp->size != record.contents.size || files_.contains(record.id)) {
                continue;
            }
            const auto contents = fingerprint(file);
            if (!contents || contents.value() != record.contents) {
                continue;
            }
            files_.emplace(record.id, file);
            log::info("project", "{} was moved to {}", display_path(path.stem()),
                      display_path(file.lexically_relative(folder_)));
            if (const auto written = write_record(file, record); !written) {
                log::warning("project", "{}", written.error().message);
            } else {
                std::error_code ignored;
                fs::remove(path, ignored); // It is next to the file now.
            }
            break;
        }
    }
}

std::optional<fs::path> AssetLibrary::find(AssetId id) const {
    const auto found = files_.find(id);
    return found == files_.end() ? std::nullopt : std::optional(found->second);
}

Result<AssetId> AssetLibrary::id_of(const fs::path& file) {
    std::error_code error;
    const fs::path path = fs::absolute(file, error).lexically_normal();
    const auto inner = path.lexically_relative(folder_);
    if (inner.empty() || *inner.begin() == "..") {
        return make_error(ErrorCode::InvalidArgument, "'{}' is not in the project",
                          display_path(file));
    }
    if (fs::exists(record_path(path), error)) {
        const auto record = read_record(record_path(path));
        if (!record) {
            return record.error();
        }
        if (find(record.value().id) != path) {
            scan(); // It is new, or a copy that needs an ID of its own.
            for (const auto& [id, known] : files_) {
                if (known == path) {
                    return id;
                }
            }
        }
        files_[record.value().id] = path;
        return record.value().id;
    }
    const auto contents = fingerprint(path);
    if (!contents) {
        return contents.error();
    }
    const Record record{AssetId::generate(), contents.value()};
    NF_RETURN_IF_ERROR(write_record(path, record));
    files_.emplace(record.id, path);
    return record.id;
}

Result<fs::path> AssetLibrary::import(const fs::path& file, const fs::path& folder) {
    std::error_code error;
    const fs::path into = folder.empty() ? folder_ / "assets" : folder;
    fs::create_directories(into, error);
    const fs::path target =
        free_path(into, display_path(file.stem()), display_path(file.extension()));
    if (!fs::copy_file(file, target, error)) {
        return make_error(ErrorCode::Io, "Cannot copy '{}' to '{}': {}", display_path(file),
                          display_path(target), error.message());
    }
    return target;
}

} // namespace nf::project
