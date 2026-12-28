// SPDX-License-Identifier: Apache-2.0
#include "nexforge/editor/document.hpp"

#include "commands.hpp"
#include "nexforge/scene/scene_file.hpp"

namespace nf::editor {
namespace {

using scene::Entity;
using scene::EntityId;

/// Old steps are forgotten beyond this, so that long sessions do not fill the memory.
constexpr std::size_t max_history = 1000;

} // namespace

Document::Document() {
    const Entity ground = scene_.create("Ground");
    const Entity cube = scene_.create("Cube");
    const Status results[] = {
        scene_.set_local(ground, {{}, {}, {10.0F, 1.0F, 10.0F}}),
        scene_.set_shape(ground, scene::ShapeComponent{scene::Shape::Plane, {0.32F, 0.34F, 0.38F}}),
        scene_.set_local(cube, {{0.0F, 0.5F, 0.0F}, {}, {1.0F, 1.0F, 1.0F}}),
        scene_.set_shape(cube, scene::ShapeComponent{scene::Shape::Cube, {0.90F, 0.28F, 0.05F}}),
    };
    for (const Status& result : results) {
        NF_VERIFY(result.ok(), "the default scene is valid");
    }
}

Document::Document(Document&&) noexcept = default;
Document& Document::operator=(Document&&) noexcept = default;
Document::~Document() = default;

Result<Document> Document::open(const std::filesystem::path& path) {
    auto scene = scene::load_scene(path);
    if (!scene) {
        return scene.error();
    }
    Document document;
    document.scene_ = std::move(scene).value();
    document.path_ = path;
    return document;
}

Status Document::save(const std::filesystem::path& path) {
    NF_RETURN_IF_ERROR(scene::save_scene(scene_, path));
    path_ = path;
    saved_revision_ = revision();
    end_gesture();
    return {};
}

void Document::select(EntityId id) { selection_ = scene_.find(id) == Entity{} ? EntityId{} : id; }

Result<Entity> Document::find(EntityId id) const {
    const Entity entity = scene_.find(id);
    if (entity == Entity{}) {
        return make_error(ErrorCode::NotFound, "The entity {} does not exist", id.to_string());
    }
    return entity;
}

void Document::execute(std::unique_ptr<Command> command) {
    command->apply(scene_);
    const EntityId subject = command->subject();

    // Whatever was undone cannot be redone after a new change.
    const bool had_redo = can_redo();
    history_.erase(history_.begin() + static_cast<std::ptrdiff_t>(position_), history_.end());
    const std::uint64_t revision = next_revision_++;
    if (!had_redo && !history_.empty() && history_.back().gesture == gesture_ &&
        history_.back().command->absorb(*command)) {
        history_.back().revision = revision;
    } else {
        history_.push_back({std::move(command), revision, gesture_});
        ++position_;
    }
    if (history_.size() > max_history) {
        first_revision_ = history_.front().revision;
        history_.erase(history_.begin());
        --position_;
    }
    select(subject);
}

Result<EntityId> Document::create(std::string name, std::optional<scene::ShapeComponent> shape,
                                  EntityId parent, const scene::Transform& local) {
    Entity parent_entity;
    if (parent.valid()) {
        const auto found = find(parent);
        if (!found) {
            return found.error();
        }
        parent_entity = found.value();
    }
    if (shape && !is_finite(shape->colour)) {
        return make_error(ErrorCode::InvalidArgument, "The colour is not finite");
    }
    if (!local.valid()) {
        return make_error(ErrorCode::InvalidArgument,
                          "The position, rotation or scale is not valid");
    }
    std::string label = "Create " + name;
    Subtree subtree = Subtree::single(std::move(name), local, shape, parent,
                                      scene_.children(parent_entity).size());
    const EntityId id = subtree.root();
    execute(make_create_command(std::move(label), std::move(subtree)));
    return id;
}

Result<EntityId> Document::duplicate(EntityId id) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    Subtree subtree = Subtree::copy_from(scene_, entity.value());
    subtree.renew_ids();
    subtree.set_index(scene_.sibling_index(entity.value()) + 1);
    const EntityId copy = subtree.root();
    execute(make_create_command("Duplicate " + scene_.name(entity.value()), std::move(subtree)));
    return copy;
}

Status Document::destroy(EntityId id) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    execute(make_destroy_command("Delete " + scene_.name(entity.value()),
                                 Subtree::copy_from(scene_, entity.value())));
    return {};
}

Status Document::rename(EntityId id, std::string name) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    const std::string before = scene_.name(entity.value());
    if (name != before) {
        execute(make_rename_command("Rename " + before, id, before, std::move(name)));
    }
    return {};
}

Status Document::set_transform(EntityId id, const scene::Transform& transform) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    if (!transform.valid()) {
        return make_error(ErrorCode::InvalidArgument,
                          "The position, rotation or scale is not valid");
    }
    const scene::Transform before = scene_.local(entity.value());
    if (transform != before) {
        execute(
            make_transform_command("Move " + scene_.name(entity.value()), id, before, transform));
    }
    return {};
}

Status Document::set_shape(EntityId id, const std::optional<scene::ShapeComponent>& shape) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    if (shape && !is_finite(shape->colour)) {
        return make_error(ErrorCode::InvalidArgument, "The colour is not finite");
    }
    const auto before = scene_.shape(entity.value());
    if (shape != before) {
        execute(make_shape_command("Change shape of " + scene_.name(entity.value()), id, before,
                                   shape));
    }
    return {};
}

Status Document::reparent(EntityId id, EntityId parent) {
    const auto entity = find(id);
    if (!entity) {
        return entity.error();
    }
    Entity new_parent;
    if (parent.valid()) {
        const auto found = find(parent);
        if (!found) {
            return found.error();
        }
        new_parent = found.value();
    }
    const Entity old_parent = scene_.parent(entity.value());
    if (new_parent == old_parent) {
        return {};
    }
    const Placement before{old_parent == Entity{} ? EntityId{} : scene_.id(old_parent),
                           scene_.sibling_index(entity.value()), scene_.local(entity.value())};
    // Scene knows how to keep the place in the world. Let it do the work once, note the
    // result, and put everything back for the command.
    NF_RETURN_IF_ERROR(
        scene_.set_parent(entity.value(), new_parent, scene::ReparentMode::KeepWorld));
    const Placement after{parent, scene_.sibling_index(entity.value()),
                          scene_.local(entity.value())};
    auto command = make_reparent_command("Move " + scene_.name(entity.value()) + " in hierarchy",
                                         id, before, after);
    command->revert(scene_);
    execute(std::move(command));
    return {};
}

std::string Document::undo_label() const {
    return can_undo() ? history_[position_ - 1].command->label() : "";
}

std::string Document::redo_label() const {
    return can_redo() ? history_[position_].command->label() : "";
}

void Document::undo() {
    if (can_undo()) {
        Command& command = *history_[--position_].command;
        command.revert(scene_);
        select(command.subject());
        end_gesture();
    }
}

void Document::redo() {
    if (can_redo()) {
        Command& command = *history_[position_++].command;
        command.apply(scene_);
        select(command.subject());
        end_gesture();
    }
}

} // namespace nf::editor
