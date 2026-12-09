#include "editor/selection.h"

#include <algorithm>

#include <imgui.h>

#include "editor/edit_document.h"
#include "editor/editor_session.h"
#include "editor/shown_level.h"

namespace skynet::editor {

void Selection::select(const OutlinerItem& item) {
    primary_ = item;
    extra_.clear();
    reveal_ = true;
}

void Selection::clear() {
    primary_.reset();
    extra_.clear();
}

void Selection::set(const std::string& instance, const std::vector<int>& keys) {
    primary_ = OutlinerItem{instance, keys.front()};
    extra_.clear();
    for (std::size_t i = 1; i < keys.size(); ++i) {
        extra_.push_back(OutlinerItem{instance, keys[i]});
    }
}

void Selection::select_keys(const std::vector<int>& keys) {
    if (keys.empty() || !shown_.instance()) {
        return;
    }
    set(*shown_.instance(), keys);
    reveal_ = true;
}

bool Selection::add(const OutlinerItem& item) {
    if (!ImGui::GetIO().KeyCtrl || item.is_instance() || !primary_ ||
        primary_->is_instance() || primary_->instance != item.instance) {
        return false;
    }
    toggle(item);
    return true;
}

void Selection::toggle(const OutlinerItem& item) {
    const OutlinerItem primary = *primary_;
    if (item != primary) {
        const auto found = std::find(extra_.begin(), extra_.end(), item);
        if (found == extra_.end()) {
            extra_.push_back(item);
        } else {
            extra_.erase(found);
        }
        return;
    }

    // The primary taken out: the next one is primary.
    const auto next = std::find_if(extra_.begin(), extra_.end(),
                                   [&primary](const OutlinerItem& e) {
                                       return e.instance == primary.instance;
                                   });
    if (next != extra_.end()) {
        primary_ = *next;
        extra_.erase(next);
    }
}

bool Selection::entity(std::string& instance,
                       const formats::MapEntity*& entity) const {
    entity = nullptr;
    EditDocument* const doc = session_.doc();
    if (doc == nullptr || !primary_ || primary_->is_instance() ||
        !shown_.instance() || primary_->instance != *shown_.instance()) {
        return false;
    }

    const std::optional<std::string> layer =
        session_.layer_of(primary_->instance);
    if (!layer) {
        return false;
    }

    const formats::MapEntity* found =
        doc->map(*layer).try_get_entity_at(primary_->entity);
    if (found == nullptr) {
        return false;
    }

    instance = primary_->instance;
    entity = found;
    return true;
}

bool Selection::entities(const std::string& instance,
                         std::vector<formats::MapEntity>& entities) const {
    entities.clear();
    EditDocument* const doc = session_.doc();
    if (doc == nullptr || !primary_ || primary_->is_instance() ||
        primary_->instance != instance) {
        return false;
    }

    const std::optional<std::string> layer = session_.layer_of(instance);
    if (!layer) {
        return false;
    }

    const formats::MapFile& map = doc->map(*layer);
    const formats::MapEntity* primary = map.try_get_entity_at(primary_->entity);
    if (primary == nullptr) {
        return false;
    }

    entities.push_back(*primary);
    for (const OutlinerItem& item : extra_) {
        if (item.instance != primary_->instance) {
            continue;
        }
        if (const formats::MapEntity* found =
                map.try_get_entity_at(item.entity)) {
            entities.push_back(*found);
        }
    }
    return true;
}

std::vector<int> Selection::keys(std::string& layer) const {
    layer.clear();
    if (!shown_.instance()) {
        return {};
    }

    std::vector<formats::MapEntity> selected;
    if (!entities(*shown_.instance(), selected)) {
        return {};
    }
    const std::optional<std::string> found = shown_.layer();
    if (!found) {
        return {};
    }
    layer = *found;

    std::vector<int> keys;
    keys.reserve(selected.size());
    for (const formats::MapEntity& entity : selected) {
        keys.push_back(entity.file_offset);
    }
    return keys;
}

}  // namespace skynet::editor
