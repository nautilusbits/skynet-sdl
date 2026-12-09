#include "editor/outliner_states.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "editor/edit_document.h"

namespace skynet::editor {
namespace {

namespace fs = std::filesystem;

using retroeng::editor::UndoCommand;

void write_file(const std::string& path,
                const std::vector<std::uint8_t>& bytes) {
    const std::string temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("cannot write " + temp);
        }
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    std::error_code error;
    fs::rename(temp, path, error);
    if (error) {
        fs::remove(path);
        fs::rename(temp, path);
    }
}

retroeng::JsonItem key_array(const std::set<int>& keys) {
    retroeng::JsonItem array = retroeng::JsonItem::new_array();
    for (const int key : keys) {
        array.add(key);
    }
    return array;
}

}  // namespace

/// One outliner toggle; never merges.
class OutlinerStateCommand : public UndoCommand {
public:
    OutlinerStateCommand(OutlinerStates& owner, std::string layer,
                         std::string label,
                         std::shared_ptr<const OutlinerStates::State> before,
                         std::shared_ptr<const OutlinerStates::State> after)
        : owner_(owner),
          layer_(std::move(layer)),
          label_(std::move(label)),
          before_(std::move(before)),
          after_(std::move(after)) {}

    std::string label() const override { return label_; }
    void do_it() override { owner_.put(layer_, after_); }
    void undo() override { owner_.put(layer_, before_); }
    bool try_merge(const UndoCommand&) override { return false; }

private:
    OutlinerStates& owner_;
    std::string layer_;
    std::string label_;
    std::shared_ptr<const OutlinerStates::State> before_;
    std::shared_ptr<const OutlinerStates::State> after_;
};

std::shared_ptr<const OutlinerStates::State> OutlinerStates::State::with(
    EntityFlag flag, std::set<int> keys) const {
    auto made = std::make_shared<State>(*this);
    if (flag == EntityFlag::Hidden) {
        made->hidden = std::move(keys);
    } else {
        made->locked = std::move(keys);
    }
    return made;
}

OutlinerStates::OutlinerStates(retroeng::editor::UndoStack& history)
    : history_(history) {}

std::string OutlinerStates::path_of(const std::string& layer) {
    return "editor/" + layer + ".outliner.json";
}

OutlinerStates::Entry& OutlinerStates::get(const std::string& layer) {
    const auto found = layers_.find(layer);
    if (found != layers_.end()) {
        return found->second;
    }
    const auto none = std::make_shared<const State>();
    return layers_.emplace(layer, Entry{none, none}).first->second;
}

void OutlinerStates::put(const std::string& layer,
                         std::shared_ptr<const State> value) {
    get(layer).now = std::move(value);
    if (changed) {
        changed(layer);
    }
}

const std::set<int>& OutlinerStates::of(const std::string& layer,
                                        EntityFlag flag) {
    return get(layer).now->of(flag);
}

bool OutlinerStates::has(const std::string& layer, int key, EntityFlag flag) {
    return get(layer).now->of(flag).count(key) != 0;
}

std::set<int> OutlinerStates::unpickable(const std::string& layer) {
    const State& state = *get(layer).now;
    if (state.locked.empty()) {
        return state.hidden;
    }
    std::set<int> keys = state.hidden;
    keys.insert(state.locked.begin(), state.locked.end());
    return keys;
}

void OutlinerStates::set(const std::string& layer, const std::set<int>& keys,
                         EntityFlag flag, FlagValue value) {
    const auto before = get(layer).now;
    const std::set<int>& now = before->of(flag);
    std::set<int> next;
    if (value == FlagValue::On) {
        next = now;
        next.insert(keys.begin(), keys.end());
    } else {
        std::set_difference(now.begin(), now.end(), keys.begin(), keys.end(),
                            std::inserter(next, next.end()));
    }
    if (next == now) {
        return;
    }

    const std::string label =
        flag == EntityFlag::Hidden
            ? (value == FlagValue::On ? "Hide" : "Show")
            : (value == FlagValue::On ? "Lock" : "Unlock");
    history_.execute(std::make_unique<OutlinerStateCommand>(
        *this, layer, label, before, before->with(flag, std::move(next))));
}

formats::MapFile OutlinerStates::without(EditDocument& doc,
                                         const std::string& layer,
                                         const std::set<int>& hidden) {
    const mods::MapLayer& edits_now = doc.layer(layer);
    std::set<int> added;
    for (const mods::MapEdit& edit : edits_now.edits()) {
        if (edit.op == mods::MapEditOp::Add) {
            added.insert(edit.key);
        }
    }
    const formats::MapFile& map = doc.map(layer);
    std::vector<mods::MapEdit> edits;
    for (const mods::MapEdit& edit : edits_now.edits()) {
        if (!(added.count(edit.key) != 0 && hidden.count(edit.key) != 0)) {
            edits.push_back(edit);
        }
    }
    for (const int key : hidden) {
        if (added.count(key) == 0 && map.try_get_entity_at(key) != nullptr) {
            edits.push_back(mods::MapEdit::remove(key));
        }
    }
    try {
        return mods::MapLayer(edits_now.base(), std::move(edits),
                                    edits_now.names())
            .apply(doc.map_number(layer), doc.base_map(layer));
    } catch (const mods::MapLayerException& e) {
        retroeng::Log::warn("Edit", layer +
                                        ": the hidden entities stay drawn (" +
                                        e.what() + ")");
        return map;
    }
}

void OutlinerStates::load(const retroeng::VirtualFileSystem* vfs,
                          const std::string& layer) {
    if (vfs == nullptr || !mods::MapLayer::is_layer_name(layer)) {
        return;
    }
    const std::optional<std::vector<std::uint8_t>> bytes =
        vfs->try_read_all_bytes(path_of(layer));
    if (!bytes) {
        return;
    }
    try {
        const auto state = std::make_shared<const State>(parse(*bytes));
        get(layer) = Entry{state, state};
    } catch (const retroeng::JsonDataException& e) {
        retroeng::Log::warn("Edit", path_of(layer) + ": " + e.what() +
                                        "; nothing hidden or locked");
    }
}

std::vector<std::string> OutlinerStates::save(const std::string& mod_folder,
                                              LayoutSave which) {
    std::vector<std::string> written;
    for (const auto& [layer, entry] : layers_) {
        const bool is_changed = entry.now != entry.saved;
        if (!(is_changed ||
              (which == LayoutSave::NonEmpty && !entry.now->is_empty()))) {
            continue;
        }
        const std::string path =
            (fs::path(mod_folder) / path_of(layer)).string();
        if (entry.now->is_empty()) {
            std::error_code error;
            fs::remove(path, error);
            continue;
        }
        fs::create_directories(fs::path(path).parent_path());
        write_file(path, to_bytes(layer, *entry.now));
        written.push_back(path_of(layer));
    }
    return written;
}

void OutlinerStates::mark_saved() {
    for (auto& [layer, entry] : layers_) {
        (void)layer;
        entry.saved = entry.now;
    }
}

OutlinerStates::State OutlinerStates::parse(
    const std::vector<std::uint8_t>& bytes) {
    const retroeng::JsonItem root =
        retroeng::JsonItem::parse(
            std::string_view(reinterpret_cast<const char*>(bytes.data()),
                             bytes.size()))
            .as_object();
    const retroeng::JsonItem& format = root.member("format");
    if (format.as_string() != format_name) {
        throw format.error(std::string("expected \"") + format_name + "\"");
    }
    const retroeng::JsonItem& version_item = root.member("version");
    if (version_item.as_int() != version) {
        throw version_item.error("version " + std::to_string(version) +
                                 " is the one this build reads");
    }

    auto keys = [&](std::string_view name) {
        std::set<int> list;
        for (const retroeng::JsonPtr& key : root.member(name).items()) {
            list.insert(key->as_int(0, std::numeric_limits<int>::max()));
        }
        return list;
    };
    return State{keys("hidden"), keys("locked")};
}

std::vector<std::uint8_t> OutlinerStates::to_bytes(const std::string& layer,
                                                   const State& state) {
    retroeng::JsonItem root = retroeng::JsonItem::new_object();
    root.add("format", format_name);
    root.add("version", version);
    root.add("layer", layer);
    root.add("hidden", key_array(state.hidden));
    root.add("locked", key_array(state.locked));
    retroeng::JsonWriter writer(true);
    root.write_to(writer);
    std::string text = writer.take_text();
    text += '\n';
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

}  // namespace skynet::editor
