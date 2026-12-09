#include "editor/edit_document.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/core/mod_manifest.h"
#include "formats/game_data.h"

namespace skynet::editor {
namespace {

namespace fs = std::filesystem;

using retroeng::editor::UndoCommand;

std::string hex_bytes(const std::vector<std::uint8_t>& bytes) {
    static const char* digits = "0123456789ABCDEF";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const std::uint8_t b : bytes) {
        text.push_back(digits[b >> 4]);
        text.push_back(digits[b & 15]);
    }
    return text;
}

std::string json_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                out.push_back(c);
                break;
        }
    }
    return out;
}

std::string join(const std::map<std::string, int>& fields) {
    std::string text;
    for (const auto& [name, value] : fields) {
        (void)value;
        if (!text.empty()) {
            text += ',';
        }
        text += name;
    }
    return text;
}

void append_text(std::string& text, std::string_view name, std::string_view value) {
    text += name;
    text += '=';
    text += value;
    text += ';';
}

void append_int(std::string& text, std::string_view name, long long value) {
    append_text(text, name, std::to_string(value));
}

}  // namespace

/// Steps of other stores already applied, undone and redone as one (the
/// terrains and mission a restore brings back).
class StepList : public UndoCommand {
public:
    StepList(std::string label, std::vector<std::unique_ptr<UndoCommand>> steps)
        : label_(std::move(label)), steps_(std::move(steps)) {}

    std::string label() const override { return label_; }
    void do_it() override {
        for (const std::unique_ptr<UndoCommand>& step : steps_) {
            step->do_it();
        }
    }
    void undo() override {
        for (auto step = steps_.rbegin(); step != steps_.rend(); ++step) {
            (*step)->undo();
        }
    }
    bool try_merge(const UndoCommand&) override { return false; }

    /// One more step, already applied.
    void add(std::unique_ptr<UndoCommand> step) {
        steps_.push_back(std::move(step));
    }

private:
    std::string label_;
    std::vector<std::unique_ptr<UndoCommand>> steps_;
};

/// One mission edit: set_mission's step.
class EditMissionCommand : public UndoCommand {
public:
    EditMissionCommand(EditDocument& doc, std::string label,
                       std::shared_ptr<const missions::MissionFile> before,
                       std::shared_ptr<const missions::MissionFile> after)
        : doc_(doc),
          label_(std::move(label)),
          before_(std::move(before)),
          after_(std::move(after)) {}

    std::string label() const override { return label_; }
    void do_it() override { doc_.put_mission(after_); }
    void undo() override { doc_.put_mission(before_); }
    bool try_merge(const UndoCommand&) override { return false; }

private:
    EditDocument& doc_;
    std::string label_;
    std::shared_ptr<const missions::MissionFile> before_;
    std::shared_ptr<const missions::MissionFile> after_;
};

/// One layer edit; a set of the same key merges until end_drag().
class EditLayerCommand : public UndoCommand {
public:
    EditLayerCommand(EditDocument& doc, std::string layer, std::string label,
                     std::shared_ptr<const mods::MapLayer> before,
                     std::shared_ptr<const mods::MapLayer> after,
                     std::optional<std::string> merge)
        : doc_(doc),
          layer_(std::move(layer)),
          label_(std::move(label)),
          before_(std::move(before)),
          after_(std::move(after)),
          merge_(std::move(merge)) {}

    std::string label() const override { return label_; }
    void do_it() override { doc_.put(layer_, after_); }
    void undo() override { doc_.put(layer_, before_); }

    bool try_merge(const UndoCommand& next) override {
        if (!merge_) {
            return false;
        }
        const auto* other = dynamic_cast<const EditLayerCommand*>(&next);
        if (other == nullptr || other->merge_ != merge_ ||
            other->layer_ != layer_) {
            return false;
        }
        after_ = other->after_;
        return true;
    }

    const std::optional<std::string>& merge_key() const { return merge_; }
    const std::string& layer_name() const { return layer_; }

private:
    EditDocument& doc_;
    std::string layer_;
    std::string label_;
    std::shared_ptr<const mods::MapLayer> before_;
    std::shared_ptr<const mods::MapLayer> after_;
    std::optional<std::string> merge_;
};

/// A group's layer edits as one step.
class EditGroupCommand : public UndoCommand {
public:
    struct Change {
        std::string layer;
        std::shared_ptr<const mods::MapLayer> before;
        std::shared_ptr<const mods::MapLayer> after;
    };

    EditGroupCommand(EditDocument& doc, std::string label,
                     std::vector<Change> layers,
                     std::unique_ptr<UndoCommand> also,
                     std::optional<std::string> merge)
        : doc_(doc),
          label_(std::move(label)),
          layers_(std::move(layers)),
          also_(std::move(also)),
          merge_(std::move(merge)) {}

    std::string label() const override { return label_; }

    // The other store first: a layer's rebuild may read it.
    void do_it() override {
        if (also_ != nullptr) {
            also_->do_it();
        }
        for (const Change& change : layers_) {
            doc_.put(change.layer, change.after);
        }
    }

    void undo() override {
        for (const Change& change : layers_) {
            doc_.put(change.layer, change.before);
        }
        if (also_ != nullptr) {
            also_->undo();
        }
    }

    // A group of the same key: its layers' afters taken over (a layer new to
    // this step keeps its before).
    bool try_merge(const UndoCommand& next) override {
        if (!merge_) {
            return false;
        }
        const auto* other = dynamic_cast<const EditGroupCommand*>(&next);
        if (other == nullptr || other->merge_ != merge_ || other->also_ != nullptr) {
            return false;
        }
        for (const Change& change : other->layers_) {
            const auto found = std::find_if(
                layers_.begin(), layers_.end(), [&](const Change& mine) {
                    return mine.layer == change.layer;
                });
            if (found == layers_.end()) {
                layers_.push_back(change);
            } else {
                found->after = change.after;
            }
        }
        return true;
    }

private:
    EditDocument& doc_;
    std::string label_;
    std::vector<Change> layers_;
    std::unique_ptr<UndoCommand> also_;
    std::optional<std::string> merge_;
};

EditDocument::EditDocument() : layouts_(history_), outliner_(history_) {}

void EditDocument::add_layer(std::string layer, int number,
                             formats::MapFile base_map,
                             std::optional<mods::MapLayer> edits) {
    mods::MapLayer made = edits ? std::move(*edits)
                                : mods::MapLayer(missions::MissionFile::map_name(number), {});
    (void)made.apply(number, base_map);
    auto value = std::make_shared<const mods::MapLayer>(std::move(made));
    if (layers_.find(layer) == layers_.end()) {
        order_.push_back(layer);
    }
    layers_.insert_or_assign(layer,
                             Entry(number, std::move(base_map), value));
}

std::unique_ptr<EditDocument> EditDocument::load(
    formats::GameData& data,
    std::shared_ptr<const missions::MissionFile> mission,
    retroeng::VirtualFileSystem* vfs) {
    auto doc = std::make_unique<EditDocument>();
    doc->mission_ = std::move(mission);
    doc->saved_mission_ = doc->mission_;
    doc->loaded_mission_ = doc->mission_;
    if (doc->mission_ != nullptr) {
        doc->mission_path_ =
            missions::MissionFile::path_of(doc->mission_->number());
        std::unique_ptr<formats::BsaArchive> archive = data.open_map_archive();
        if (archive == nullptr) {
            return doc;
        }
        for (const retroeng::WorldInstance& instance :
             doc->mission_->world().instances()) {
            doc->load_layer(*archive, instance, vfs);
        }
    }
    return doc;
}

bool EditDocument::ensure_layer(formats::GameData& data,
                                const retroeng::WorldInstance& instance,
                                retroeng::VirtualFileSystem* vfs) {
    if (layers_.find(instance.layer) != layers_.end()) {
        return true;
    }
    std::unique_ptr<formats::BsaArchive> archive = data.open_map_archive();
    if (archive != nullptr) {
        load_layer(*archive, instance, vfs);
    }
    return layers_.find(instance.layer) != layers_.end();
}

void EditDocument::load_layer(formats::BsaArchive& archive,
                              const retroeng::WorldInstance& instance,
                              retroeng::VirtualFileSystem* vfs) {
    const int number = missions::MissionFile::layer_map(instance, vfs);
    if (layers_.find(instance.layer) != layers_.end() || number < 0) {
        return;
    }
    const std::optional<std::vector<std::uint8_t>> bytes =
        formats::GameData::map_bytes(archive, number);
    if (!bytes) {
        return;
    }
    std::optional<formats::MapFile> raw = formats::MapFile::parse(*bytes);
    if (!raw) {
        return;
    }
    const formats::MapFile raw_map = std::move(*raw);
    try {
        add_layer(instance.layer, number, raw_map,
                  mods::MapLayers::find(vfs, instance.layer));
        layouts_.load(vfs, instance.layer);
        outliner_.load(vfs, instance.layer);
    } catch (const mods::MapLayerException& e) {
        retroeng::Log::warn("Edit", std::string(mods::MapLayer::path_of(
                                        instance.layer)) +
                                        ": " + e.what() +
                                        "; editing it from empty");
        add_layer(instance.layer, number, raw_map);
    }
}

void EditDocument::set_mission(
    std::shared_ptr<const missions::MissionFile> after,
    const std::string& label) {
    if (mission_ == nullptr) {
        throw std::logic_error("the document has no mission");
    }
    history_.execute(
        std::make_unique<EditMissionCommand>(*this, label, mission_, std::move(after)));
}

void EditDocument::put_mission(
    std::shared_ptr<const missions::MissionFile> value) {
    mission_ = std::move(value);
    if (mission_changed) {
        mission_changed();
    }
}

const mods::MapLayer& EditDocument::layer(const std::string& layer) const {
    return *get(layer).layer;
}

const formats::MapFile& EditDocument::base_map(const std::string& layer) const {
    return get(layer).base;
}

int EditDocument::map_number(const std::string& layer) const {
    return get(layer).number;
}

const formats::MapFile& EditDocument::map(const std::string& layer) {
    Entry& entry = get(layer);
    if (!entry.map) {
        entry.map = entry.layer->apply(entry.number, entry.base);
    }
    return *entry.map;
}

void EditDocument::set_field(const std::string& layer, int key,
                             const std::string& field, int value) {
    set_fields(layer, key, std::map<std::string, int>{{field, value}});
}

void EditDocument::set_fields(const std::string& layer, int key,
                              const std::map<std::string, int>& input,
                              std::optional<std::string> name,
                              std::optional<std::string> label) {
    const std::map<std::string, int> checked = fields(input);
    const LayerPtr before = get(layer).layer;
    const LayerPtr after =
        with_set(layer, *before, key, checked, name);
    const std::optional<std::string> merge =
        name ? std::nullopt
             : std::optional<std::string>("set " + std::to_string(key) + " " +
                                          join(checked));
    run(layer,
        label.value_or(checked.size() == 1 && !name
                           ? "Set " + checked.begin()->first
                           : "Set fields"),
        before, after, merge);
}

void EditDocument::edit_link(const std::string& layer, int key,
                             std::optional<int> act, std::optional<int> next,
                             std::optional<int> destroy_type,
                             std::optional<int> destroy_param) {
    std::map<std::string, int> changed;
    if (act) {
        changed["act"] = *act;
    }
    if (next) {
        changed["next"] = *next;
    }
    if (destroy_type) {
        changed["destroyType"] = *destroy_type;
    }
    if (destroy_param) {
        changed["destroyParam"] = *destroy_param;
    }
    if (!changed.empty()) {
        set_fields(layer, key, changed, std::nullopt, "Edit link");
    }
}

int EditDocument::add_entity(const std::string& layer,
                             const std::map<std::string, int>& input,
                             std::optional<std::string> name) {
    const std::map<std::string, int> checked = fields(input);
    if (checked.find("variant") == checked.end() &&
        checked.find("flags") == checked.end()) {
        throw mods::MapLayerException(
            "an add needs a variant (1 mesh, 2 light, 3 sprite)");
    }

    const LayerPtr before = get(layer).layer;
    int key = formats::MapFile::first_added_key;
    for (const formats::MapEntity& e : map(layer).entities()) {
        key = std::max(key, e.file_offset + 1);
    }
    for (const mods::MapEdit& edit : before->edits()) {
        key = std::max(key, edit.key + 1);
    }

    std::vector<mods::MapEdit> edits = before->edits();
    edits.push_back(mods::MapEdit{mods::MapEditOp::Add, key, checked, name});
    const LayerPtr after = std::make_shared<const mods::MapLayer>(
        before->base(), std::move(edits), before->names());
    (void)check(layer, *after);
    run(layer, "Add entity", before, after, std::nullopt);
    return key;
}

void EditDocument::delete_entity(const std::string& layer, int key) {
    const LayerPtr before = get(layer).layer;
    if (map(layer).try_get_entity_at(key) == nullptr) {
        throw mods::MapLayerException(
            "delete " + std::to_string(key) +
            ": the map has no entity under that key");
    }

    const bool added =
        std::any_of(before->edits().begin(), before->edits().end(),
                    [&](const mods::MapEdit& e) {
                        return e.key == key && e.op == mods::MapEditOp::Add;
                    });
    std::vector<mods::MapEdit> edits;
    for (const mods::MapEdit& e : before->edits()) {
        if (added) {
            if (e.key != key) {
                edits.push_back(e);
            }
        } else if (!(e.key == key && e.op == mods::MapEditOp::Set &&
                     !e.name)) {
            edits.push_back(e);
        }
    }
    if (!added) {
        edits.push_back(mods::MapEdit::remove(key));
    }
    const LayerPtr after = std::make_shared<const mods::MapLayer>(
        before->base(), std::move(edits), before->names());
    (void)check(layer, *after);
    run(layer, "Delete entity", before, after, std::nullopt);
}

void EditDocument::group(const std::string& label,
                         const std::function<void()>& body,
                         std::unique_ptr<UndoCommand> also,
                         std::function<std::string()> merge) {
    grouped(
        label,
        [&]() -> std::unique_ptr<UndoCommand> {
            body();
            return nullptr;
        },
        std::move(also), std::move(merge));
}

void EditDocument::group_with(
    const std::string& label,
    const std::function<std::unique_ptr<UndoCommand>()>& body) {
    grouped(label, body, nullptr, {});
}

void EditDocument::grouped(
    const std::string& label,
    const std::function<std::unique_ptr<UndoCommand>()>& body,
    std::unique_ptr<UndoCommand> also, std::function<std::string()> merge) {
    if (group_) {
        std::unique_ptr<UndoCommand> made = body();
        if (also != nullptr || made != nullptr) {
            throw std::logic_error(
                "a nested group takes no other store's edit");
        }
        return;
    }

    std::map<std::string, LayerPtr> made;
    group_ = &made;
    std::unique_ptr<UndoCommand> other;
    try {
        other = body();
        if (also == nullptr) {
            also = std::move(other);
        }
    } catch (...) {
        for (const auto& [layer, before] : made) {
            put(layer, before);
        }
        group_ = nullptr;
        if (also != nullptr) {
            also->undo();
        }
        throw;
    }
    group_ = nullptr;

    if (!made.empty() || also != nullptr) {
        std::vector<EditGroupCommand::Change> changes;
        changes.reserve(made.size());
        for (const auto& [layer, before] : made) {
            changes.push_back(EditGroupCommand::Change{layer, before, get(layer).layer});
        }
        history_.execute(std::make_unique<EditGroupCommand>(
            *this, label, std::move(changes), std::move(also),
            merge ? std::optional<std::string>(merge()) : std::nullopt));
    }
}

void EditDocument::end_drag() { history_.end_merge(); }

bool EditDocument::undo() { return history_.undo(); }

bool EditDocument::redo() { return history_.redo(); }

void EditDocument::mark_saved() {
    for (auto& [name, entry] : layers_) {
        (void)name;
        entry.saved = entry.layer;
    }
    saved_mission_ = mission_;
    layouts_.mark_saved();
    outliner_.mark_saved();
    history_.mark_saved();
}

std::vector<std::string> EditDocument::changed_layers() const {
    std::vector<std::string> list;
    for (const std::string& name : order_) {
        const Entry& entry = get(name);
        if (entry.changed()) {
            list.push_back(name);
        }
    }
    return list;
}

std::vector<std::string> EditDocument::save(const std::string& mod_folder,
                                            bool all) {
    std::vector<std::string> written;
    begin(mod_folder, written);
    for (const std::string& name : order_) {
        const Entry& entry = get(name);
        if (entry.changed() || (all && !entry.layer->is_empty())) {
            const std::string path = mod_folder + "/" + mods::MapLayer::path_of(name);
            write_file(path, entry.layer->to_bytes());
            written.push_back(mods::MapLayer::path_of(name));
        }
    }

    if (mission_path_ && mission_ != nullptr &&
        (mission_changed_since_save() || (all && mission_ != loaded_mission_))) {
        const fs::path path =
            fs::u8path(mod_folder) / fs::u8path(*mission_path_);
        if (!path.parent_path().empty()) {
            fs::create_directories(path.parent_path());
        }
        write_file(path.u8string(), mission_->to_json());
        written.push_back(*mission_path_);
    }

    const std::vector<std::string> layout_paths = layouts_.save(
        mod_folder, all ? LayoutSave::NonEmpty : LayoutSave::Changed);
    written.insert(written.end(), layout_paths.begin(), layout_paths.end());
    const std::vector<std::string> outliner_paths = outliner_.save(
        mod_folder, all ? LayoutSave::NonEmpty : LayoutSave::Changed);
    written.insert(written.end(), outliner_paths.begin(), outliner_paths.end());
    mark_saved();
    return written;
}

std::vector<std::string> EditDocument::write_copy(
    const std::string& mod_folder) {
    std::vector<std::string> written;
    begin(mod_folder, written);
    for (const std::string& name : order_) {
        const std::string path = mod_folder + "/" + mods::MapLayer::path_of(name);
        write_file(path, get(name).layer->to_bytes());
        written.push_back(mods::MapLayer::path_of(name));
    }
    if (mission_path_ && mission_ != nullptr &&
        mission_ != loaded_mission_) {
        const fs::path path =
            fs::u8path(mod_folder) / fs::u8path(*mission_path_);
        if (!path.parent_path().empty()) {
            fs::create_directories(path.parent_path());
        }
        write_file(path.u8string(), mission_->to_json());
        written.push_back(*mission_path_);
    }
    return written;
}

std::vector<std::string> EditDocument::restore(
    const std::string& folder, std::vector<std::unique_ptr<UndoCommand>> also) {
    constexpr const char* label = "Restore autosave";
    const auto read = [](const fs::path& path) { return read_restored(path); };
    auto others = std::make_unique<StepList>(label, std::move(also));

    // Every file read and checked before anything else changes; a refused one
    // takes back the other stores' steps.
    std::map<std::string, LayerPtr> layers;
    std::shared_ptr<const missions::MissionFile> mission;
    try {
        for (const std::string& name : order_) {
            const fs::path path =
                fs::u8path(folder) / fs::u8path(mods::MapLayer::path_of(name));
            if (!fs::exists(path)) {
                continue;
            }
            LayerPtr after = std::make_shared<const mods::MapLayer>(
                mods::MapLayer::parse(formats::ByteSpan{read(path)}));
            (void)check(name, *after);
            layers[name] = std::move(after);
        }

        if (mission_path_ && mission_ != nullptr &&
            fs::exists(fs::u8path(folder) / fs::u8path(*mission_path_))) {
            const std::vector<std::uint8_t> bytes =
                read(fs::u8path(folder) / fs::u8path(*mission_path_));
            mission = std::make_shared<const missions::MissionFile>(
                missions::MissionFile::parse(std::string_view(
                    reinterpret_cast<const char*>(bytes.data()),
                    bytes.size())));
        }
    } catch (...) {
        others->undo();
        throw;
    }

    if (mission) {
        auto step = std::make_unique<EditMissionCommand>(*this, label, mission_,
                                                         std::move(mission));
        step->do_it();
        others->add(std::move(step));
    }

    std::vector<std::string> restored;
    group(label, [&] {
        for (const auto& [name, after] : layers) {
            run(name, label, get(name).layer, after, std::nullopt);
            restored.push_back(name);
        }
    }, std::move(others));
    return restored;
}

EditDocument::RestoreChanges EditDocument::changes_in(
    const std::string& folder) const {
    RestoreChanges changes;
    for (const std::string& name : order_) {
        const fs::path path =
            fs::u8path(folder) / fs::u8path(mods::MapLayer::path_of(name));
        if (fs::exists(path) &&
            read_restored(path) != get(name).layer->to_bytes()) {
            ++changes.layers;
        }
    }

    if (mission_path_ && mission_ != nullptr) {
        const fs::path path = fs::u8path(folder) / fs::u8path(*mission_path_);
        if (fs::exists(path)) {
            const std::vector<std::uint8_t> bytes = read_restored(path);
            changes.mission =
                std::string(bytes.begin(), bytes.end()) != mission_->to_json();
        }
    }
    return changes;
}

std::vector<std::uint8_t> EditDocument::read_restored(const fs::path& path) {
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error || size > restore_max_bytes) {
        throw std::runtime_error(path.u8string() +
                                 ": too big or unreadable for an autosave");
    }
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

void EditDocument::begin(const std::string& mod_folder,
                         std::vector<std::string>& written) {
    fs::create_directories(fs::u8path(mod_folder) / "maps");
    const fs::path info =
        fs::u8path(mod_folder) / retroeng::ModManifest::file_name;
    if (!fs::exists(info)) {
        fs::path named = fs::u8path(mod_folder);
        while (!named.empty() && named.filename().empty()) {
            named = named.parent_path();
        }
        write_file(info.u8string(),
                   "{\n  \"name\": \"" + json_escape(named.filename().string()) +
                       "\"\n}\n");
        written.emplace_back(retroeng::ModManifest::file_name);
    }
}

void EditDocument::write_file(const std::string& path,
                              const std::vector<std::uint8_t>& bytes) {
    // UTF-8 paths (a mod or user folder with non-ASCII letters).
    const fs::path target = fs::u8path(path);
    const fs::path temp = fs::u8path(path + ".tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("cannot write " + temp.u8string());
        }
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        out.close();
        // A short write (disk full) must not replace the saved file.
        if (!out) {
            std::error_code ignored;
            fs::remove(temp, ignored);
            throw std::runtime_error("cannot write " + temp.u8string());
        }
    }
    std::error_code error;
    fs::rename(temp, target, error);
    if (error) {
        fs::remove(target);
        fs::rename(temp, target);
    }
}

void EditDocument::write_file(const std::string& path, std::string_view text) {
    write_file(path, std::vector<std::uint8_t>(text.begin(), text.end()));
}

void EditDocument::run(const std::string& layer, const std::string& label,
                       LayerPtr before, LayerPtr after,
                       std::optional<std::string> merge) {
    // Inside a group: applied now, recorded as one step when the group ends.
    if (group_) {
        group_->try_emplace(layer, before);
        put(layer, std::move(after));
        return;
    }
    history_.execute(std::make_unique<EditLayerCommand>(
        *this, layer, label, std::move(before), std::move(after),
        std::move(merge)));
}

void EditDocument::put(const std::string& layer, LayerPtr value) {
    Entry& entry = get(layer);
    entry.layer = std::move(value);
    entry.map.reset();
    if (layer_changed) {
        layer_changed(layer);
    }
}

std::map<std::string, int> EditDocument::fields(
    const std::map<std::string, int>& input) {
    const std::vector<std::string>& names = mods::MapLayer::field_names();
    for (const auto& [name, value] : input) {
        (void)value;
        if (std::find(names.begin(), names.end(), name) == names.end()) {
            throw mods::MapLayerException("\"" + name +
                                          "\" is not an entity field");
        }
    }
    return input;
}

formats::MapFile EditDocument::check(const std::string& layer,
                                     const mods::MapLayer& edits) {
    const Entry& entry = get(layer);
    return edits.apply(entry.number, entry.base);
}

EditDocument::LayerPtr EditDocument::with_set(
    const std::string& layer, const mods::MapLayer& before, int key,
    const std::map<std::string, int>& set,
    const std::optional<std::string>& name) {
    if (map(layer).try_get_entity_at(key) == nullptr) {
        throw mods::MapLayerException("set " + std::to_string(key) +
                                      ": the map has no entity under that key");
    }

    std::vector<mods::MapEdit> edits = before.edits();
    edits.push_back(mods::MapEdit{mods::MapEditOp::Set, key, set, name});
    const mods::MapLayer appended(before.base(), std::move(edits),
                                  before.names());
    const formats::MapFile want = check(layer, appended);

    const std::vector<mods::MapEdit>& all = before.edits();
    std::optional<std::size_t> last;
    for (std::size_t i = all.size(); i-- > 0;) {
        if (all[i].key == key) {
            last = i;
            break;
        }
    }
    if (!last || all[*last].op == mods::MapEditOp::Delete) {
        return std::make_shared<const mods::MapLayer>(appended);
    }

    const mods::MapEdit& old = all[*last];
    std::map<std::string, int> merged = old.fields;
    for (const auto& [field, value] : set) {
        merged[field] = value;
    }
    if (name) {
        merged.erase("nameIndex");
    }
    std::optional<std::string> folded_name;
    if (name) {
        folded_name = name;
    } else if (set.find("nameIndex") == set.end()) {
        folded_name = old.name;
    }

    std::vector<mods::MapEdit> folded_edits = all;
    folded_edits[*last] = mods::MapEdit{mods::MapEditOp::Set, key, merged,
                                        folded_name};
    const mods::MapLayer folded(before.base(), std::move(folded_edits),
                                before.names());
    try {
        const formats::MapFile got = check(layer, folded);
        if (got.names() != want.names()) {
            return std::make_shared<const mods::MapLayer>(appended);
        }
        const formats::MapEntity* a = got.try_get_entity_at(key);
        const formats::MapEntity* b = want.try_get_entity_at(key);
        if (a == nullptr || b == nullptr || entity_text(*a) != entity_text(*b)) {
            return std::make_shared<const mods::MapLayer>(appended);
        }
    } catch (const mods::MapLayerException&) {
        return std::make_shared<const mods::MapLayer>(appended);
    }
    return std::make_shared<const mods::MapLayer>(folded);
}

std::string EditDocument::entity_text(const formats::MapEntity& e) {
    std::string text;
    append_int(text, "actType", e.act_type);
    append_text(text, "block", hex_bytes(e.block));
    append_int(text, "cellX", e.cell_x);
    append_int(text, "cellZ", e.cell_z);
    append_int(text, "convoy", e.convoy ? 1 : 0);
    append_int(text, "enemyType", e.enemy_type);
    append_int(text, "fileOffset", e.file_offset);
    append_int(text, "flags", e.flags);
    append_int(text, "hitPoints", e.hit_points);
    append_int(text, "isActor", e.is_actor() ? 1 : 0);
    append_int(text, "isMarker", e.is_marker() ? 1 : 0);
    append_int(text, "lightEnable", e.light_enable);
    append_int(text, "lightIntensity", e.light_intensity);
    if (e.link) {
        append_int(text, "link.actType", e.link->act_type);
        append_int(text, "link.destroyParam", e.link->destroy_param);
        append_int(text, "link.destroyType", e.link->destroy_type);
        append_int(text, "link.next", e.link->next);
        append_int(text, "link.offset", e.link->offset);
        append_int(text, "link.unknown3", e.link->unknown3);
    } else {
        append_text(text, "link", "null");
    }
    append_int(text, "linkNext", e.link_next);
    append_int(text, "linkOffset", e.link_offset);
    append_int(text, "markerType", e.marker_type);
    append_int(text, "nameIndex", e.name_index);
    append_int(text, "nextInCell", e.next_in_cell);
    append_int(text, "ownLinkOffset", e.own_link_offset);
    append_int(text, "param16", e.param16);
    append_int(text, "param8", e.param8);
    append_int(text, "pitch", e.pitch);
    append_int(text, "roll", e.roll);
    append_int(text, "spriteBank", e.sprite_bank());
    append_int(text, "spriteIndex", e.sprite_index);
    append_int(text, "spriteRecord", e.sprite_record());
    append_int(text, "stateByte", e.state_byte);
    append_int(text, "sub10", e.sub10);
    append_text(text, "subRecord", hex_bytes(e.sub_record));
    append_int(text, "subRecordOffset", e.sub_record_offset);
    append_int(text, "usesDefaults", e.uses_defaults ? 1 : 0);
    append_text(text, "variant", std::to_string(static_cast<int>(e.variant())));
    append_int(text, "word4", e.word4);
    append_int(text, "x", e.x);
    append_int(text, "y", e.y);
    append_int(text, "yaw", e.yaw);
    append_int(text, "z", e.z);
    return text;
}

EditDocument::Entry& EditDocument::get(const std::string& layer) {
    const auto found = layers_.find(layer);
    if (found == layers_.end()) {
        throw std::invalid_argument("the document has no layer " + layer);
    }
    return found->second;
}

const EditDocument::Entry& EditDocument::get(
    const std::string& layer) const {
    const auto found = layers_.find(layer);
    if (found == layers_.end()) {
        throw std::invalid_argument("the document has no layer " + layer);
    }
    return found->second;
}

}  // namespace skynet::editor
