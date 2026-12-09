#include "editor/model_viewer_host.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "assets/mods/model_replacement.h"
#include "core/look.h"
#include "data/game_tables.h"
#include "editor/asset_actions.h"
#include "editor/editor_session.h"
#include "editor/editor_viewers.h"
#include "editor/editor_window.h"
#include "editor/gltf_export.h"
#include "editor/mission_opener.h"
#include "editor/mod_mounts.h"
#include "editor/save_slot.h"
#include "editor/view_choices.h"
#include "formats/ais_data.h"
#include "gameplay/enemies/enemy_models.h"

namespace skynet::editor {

namespace {

constexpr const char* on = "on";
constexpr const char* off = "off";

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string upper_ascii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

float parse_float(std::string_view text) {
    const std::string owned(text);
    char* end = nullptr;
    const float value = std::strtof(owned.c_str(), &end);
    if (end == owned.c_str()) {
        throw std::invalid_argument("not a number");
    }
    while (*end != '\0' &&
           std::isspace(static_cast<unsigned char>(*end)) != 0) {
        ++end;
    }
    if (*end != '\0') {
        throw std::invalid_argument("not a number");
    }
    return value;
}

std::vector<std::string> split_commas(std::string_view text) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = text.find(',', start);
        if (comma == std::string_view::npos) {
            parts.emplace_back(text.substr(start));
            return parts;
        }
        parts.emplace_back(text.substr(start, comma - start));
        start = comma + 1;
    }
}

retroeng::Vec3 parse_vec3(std::string_view text) {
    const std::vector<std::string> parts = split_commas(text);
    if (parts.size() != 3) {
        throw std::invalid_argument("x,y,z");
    }
    return retroeng::Vec3{parse_float(parts[0]), parse_float(parts[1]),
                          parse_float(parts[2])};
}

mods::ModelFit parse_fit(std::string_view text) {
    const std::string value = lower_ascii(std::string(text));
    if (value == "none") {
        return mods::ModelFit::None;
    }
    if (value == "height") {
        return mods::ModelFit::Height;
    }
    if (value == "width") {
        return mods::ModelFit::Width;
    }
    if (value == "box") {
        return mods::ModelFit::Box;
    }
    if (value == "stretch") {
        return mods::ModelFit::Stretch;
    }
    throw std::invalid_argument("none, height, width, box or stretch");
}

mods::ModelAlign parse_align(std::string_view text) {
    // The C# takes "center" (and only that spelling) for Centre, then parses
    // the enum ignoring case.
    if (text == "center") {
        return mods::ModelAlign::Centre;
    }
    const std::string value = lower_ascii(std::string(text));
    if (value == "base") {
        return mods::ModelAlign::Base;
    }
    if (value == "centre") {
        return mods::ModelAlign::Centre;
    }
    if (value == "origin") {
        return mods::ModelAlign::Origin;
    }
    throw std::invalid_argument("base, centre or origin");
}

}  // namespace

ModelViewerHost::ModelViewerHost(EditorSession& session, SaveSlot& save_slot,
                                 ModMounts& mods, ViewChoices& view,
                                 MissionOpener& opener, EditorWindow& window,
                                 AssetActions& assets, EditorViewers& viewers,
                                 retroeng::commands::CommandRegistry& commands)
    : session_(session),
      save_slot_(save_slot),
      mods_(mods),
      view_(view),
      opener_(opener),
      window_(window),
      assets_(assets),
      viewers_(viewers),
      commands_(commands) {}

void ModelViewerHost::attach(ModelViewer& viewer) {
    viewer.set_host(this);
    mods_.robot_models().changed = [this] { robot_models_changed(); };
    commands_.add(
        "model.replace", "model.replace <model> <file.glb>",
        [this](const retroeng::commands::CommandArgs& args) {
            return model_replace(args.word(0), ModelTarget::Prop, args.word(1));
        },
        "copies the .glb into the save mod as models/NAME.glb with a NAME.json "
        "sidecar (defaults when new); Edit > Undo takes it back");
    commands_.add(
        "robot.replace", "robot.replace <model|type> <file.glb|file.gltf>",
        [this](const retroeng::commands::CommandArgs& args) {
            return robot_replace(robot_model(args.word(0)), args.word(1));
        },
        "the whole robot as one glTF model, models/NAME.robot.glb in the save "
        "mod (a .gltf packed with its files); unsaved until File > Save, Edit > "
        "Undo takes it back");
    commands_.add(
        "model.remove", "model.remove <model>",
        [this](const retroeng::commands::CommandArgs& args) {
            return model_remove(args.word(0), ModelTarget::Prop);
        },
        "deletes the save mod's models/NAME.glb and NAME.json (one undo step)");
    commands_.add(
        "robot.revert", "robot.revert <model|type>",
        [this](const retroeng::commands::CommandArgs& args) {
            return robot_revert(robot_model(args.word(0)));
        },
        "the original robot again: File > Save deletes the save mod's "
        "models/NAME.robot.glb (one undo step)");
    commands_.add(
        "robot.remove", "robot.remove <model|type>",
        [this](const retroeng::commands::CommandArgs& args) {
            return robot_revert(robot_model(args.word(0)));
        },
        "robot.revert");
    commands_.add(
        "robot.gltf", "robot.gltf <type> [dir]",
        [this](const retroeng::commands::CommandArgs& args) {
            const std::optional<std::string> dir = args.optional_word(1);
            return robot_gltf(
                args.word(0),
                dir ? *dir : std::string(GltfExport::default_dir));
        },
        "writes robot type's assembled model as NAME.robot.glb (a joint per "
        "segment, a clip per AIS block): a start for robot.replace");
    commands_.add(
        "model.sidecar",
        "model.sidecar <model> <rotation|fit|scale|align|offset|frames> "
        "<value>",
        [this](const retroeng::commands::CommandArgs& args) {
            return model_sidecar(args.word(0), args.word(1), args.word(2));
        },
        "sets a field of the save mod's models/NAME.json (rotation/offset "
        "x,y,z; fit none|height|width|box|stretch; align base|centre|origin; "
        "frames all|0,2-5)");
    commands_.add(
        "model.original", "model.original on|off",
        [this](const retroeng::commands::CommandArgs& args) {
            return model_original(args.word(0));
        },
        "the Model Viewer draws a replaced model or robot as the original (on) "
        "or the replacement (off)");
}

void ModelViewerHost::models_changed() {
    mods_.mount_save_mod();
    assets_.refresh();
}

std::string ModelViewerHost::model_replace(const std::string& model,
                                           ModelTarget target,
                                           const std::string& glb) {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    const std::string name = ModelReplace::name_of(model);
    int frames = 1;
    if (session_.data() != nullptr) {
        enemies::EnemyModels models(session_.data());
        if (const enemies::EnemyModelInfo* info = models.get(name + ".3D")) {
            frames = info->frames;
        }
    }

    try {
        return ModelReplace::replace(session_.history(), *folder, name, target,
                                     glb, frames,
                                     [this] { models_changed(); }) +
               "; Edit > Undo takes it back";
    } catch (const std::exception& error) {
        return name + ": not replaced (" + error.what() + ")";
    }
}

std::string ModelViewerHost::robot_replace(const std::string& model,
                                           const std::string& file) {
    mods_.robot_models().mod_folder = save_slot_.folder();
    if (!mods_.robot_models().mod_folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    try {
        return mods_.robot_models().replace(session_.history(),
                                            upper_ascii(model), file) +
               "; Edit > Undo takes it back";
    } catch (const std::exception& error) {
        return model + ": not replaced (" + error.what() + ")";
    }
}

std::string ModelViewerHost::robot_revert(const std::string& model) {
    mods_.robot_models().mod_folder = save_slot_.folder();
    if (!mods_.robot_models().mod_folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    return mods_.robot_models().revert(session_.history(), upper_ascii(model));
}

std::string ModelViewerHost::robot_gltf(const std::string& word,
                                        const std::string& dir) {
    const std::shared_ptr<const formats::AisData> ais = data::GameTables::ais();
    int type = 0;
    const bool digits =
        !word.empty() && std::all_of(word.begin(), word.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c)) != 0;
        });
    if (!digits ||
        std::from_chars(word.data(), word.data() + word.size(), type).ec !=
            std::errc() ||
        ais == nullptr || type >= static_cast<int>(ais->types().size())) {
        throw retroeng::commands::CommandUsageException(
            "robot.gltf <type> [dir]");
    }

    const formats::EnemyType& robot =
        ais->types()[static_cast<std::size_t>(type)];
    std::optional<std::vector<std::uint8_t>> glb;
    if (session_.data() != nullptr) {
        glb = GltfExport(*session_.data(), ais.get()).to_glb(robot);
    }
    if (!glb) {
        return "type " + std::to_string(type) + ": its model does not load";
    }

    const std::filesystem::path path =
        std::filesystem::path(dir) /
        GltfExport::file_name(
            upper_ascii(ModelReplace::name_of(robot.model_file)),
            RobotSegments::With);
    try {
        std::filesystem::create_directories(std::filesystem::path(dir));
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) {
            throw std::runtime_error("cannot write " + path.string());
        }
        stream.write(reinterpret_cast<const char*>(glb->data()),
                     static_cast<std::streamsize>(glb->size()));
        if (!stream) {
            throw std::runtime_error("cannot write " + path.string());
        }
    } catch (const std::exception& error) {
        return "type " + std::to_string(type) + ": not exported (" +
               error.what() + ")";
    }

    std::error_code error;
    const std::filesystem::path full = std::filesystem::absolute(path, error);
    return "type " + std::to_string(type) + ": glTF written to " +
           (error ? path.string() : full.string());
}

std::string ModelViewerHost::model_remove(const std::string& model,
                                          ModelTarget target) {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    try {
        return ModelReplace::remove(session_.history(), *folder, model, target,
                                    [this] { models_changed(); });
    } catch (const std::exception& error) {
        return model + ": not removed (" + error.what() + ")";
    }
}

std::string ModelViewerHost::model_sidecar(const std::string& model,
                                           const std::string& field,
                                           const std::string& value) {
    const std::optional<std::string> folder = save_slot_.folder();
    const std::optional<mods::ModelSidecar> read =
        folder ? ModelReplace::read_sidecar(*folder, model) : std::nullopt;
    if (!read) {
        return model + ": the save mod has no models/" +
               ModelReplace::name_of(model) + ".glb";
    }

    if (field != "rotation" && field != "offset" && field != "scale" &&
        field != "fit" && field != "align" && field != "frames") {
        throw retroeng::commands::CommandUsageException(
            "no field " + field +
            ": rotation, fit, scale, align, offset or frames");
    }

    mods::ModelSidecar sidecar = *read;
    try {
        if (field == "rotation") {
            sidecar.rotation = parse_vec3(value);
        } else if (field == "offset") {
            sidecar.offset = parse_vec3(value);
        } else if (field == "scale") {
            sidecar.scale = parse_float(value);
        } else if (field == "fit") {
            sidecar.fit = parse_fit(value);
        } else if (field == "align") {
            sidecar.align = parse_align(value);
        } else {
            const std::pair<std::vector<int>, bool> parsed =
                ModelReplace::parse_frames(value);
            sidecar.frames = parsed.first;
            sidecar.all_frames = parsed.second;
        }
    } catch (const std::exception& error) {
        return field + " '" + value + "': " + error.what();
    }

    return sidecar_write(model, sidecar);
}

std::string ModelViewerHost::sidecar_write(const std::string& model,
                                           const mods::ModelSidecar& sidecar) {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    try {
        return ModelReplace::set_sidecar(session_.history(), *folder, model,
                                         sidecar, [this] { models_changed(); });
    } catch (const std::exception& error) {
        return model + ": sidecar not written (" + error.what() + ")";
    }
}

std::string ModelViewerHost::model_original(const std::string& state) {
    if (state != on && state != off) {
        throw retroeng::commands::CommandUsageException(
            "model.original on|off");
    }

    ModelViewer* viewer = viewers_.model_viewer();
    if (viewer == nullptr) {
        return "Model Viewer: no renderer or data set";
    }
    viewer->set_show_original(state == on);
    return viewer->show_original() ? "Model Viewer: the original"
                                   : "Model Viewer: the replacement";
}

std::string ModelViewerHost::robot_model(const std::string& word) const {
    // int.TryParse(word, NumberStyles.None): digits only, in range; anything
    // else is a model name.
    const bool digits =
        !word.empty() && std::all_of(word.begin(), word.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c)) != 0;
        });
    if (!digits) {
        return word;
    }

    int type = 0;
    const std::from_chars_result parsed =
        std::from_chars(word.data(), word.data() + word.size(), type);
    if (parsed.ec != std::errc() || parsed.ptr != word.data() + word.size()) {
        return word;
    }

    const std::shared_ptr<const formats::AisData> ais = data::GameTables::ais();
    if (ais && type >= 0 && type < static_cast<int>(ais->types().size()) &&
        !ais->types()[static_cast<std::size_t>(type)].model_file.empty()) {
        return ModelReplace::name_of(
            ais->types()[static_cast<std::size_t>(type)].model_file);
    }
    throw retroeng::commands::CommandUsageException("no robot type " + word);
}

void ModelViewerHost::robot_models_changed() {
    if (!save_slot_.name()) {
        return;
    }

    mods_.mount_on_top(*save_slot_.name());
    assets_.refresh();
}

void ModelViewerHost::export_model(const std::string& model) {
    window_.dialogs().open_folder(
        window_.window(), std::nullopt,
        [this, model](const std::optional<std::string>& picked) {
            if (picked) {
                assets_.run_command("model.gltf " + model + " \"" + *picked +
                                    "\"");
            }
        },
        std::optional<std::string>("Export " + model + " as glTF"));
}

void ModelViewerHost::replace_model(const std::string& model,
                                    ModelTarget target) {
    // The picked file's name goes into the command the same way the C#
    // interpolates it (quoted, so a path with spaces stays one word).
    window_.dialogs().open_file(
        window_.window(), std::nullopt,
        [this, model, target](std::optional<std::string> picked) {
            if (picked) {
                assets_.run_command(
                    std::string(target == ModelTarget::Robot ? "robot"
                                                             : "model") +
                    ".replace " + model + " \"" + *picked + "\"");
            }
        },
        std::optional<std::string>("Replace " + model +
                                   " with a 3D model (.glb)"));
}

void ModelViewerHost::remove_model(const std::string& model,
                                   ModelTarget target) {
    assets_.run_command(
        std::string(target == ModelTarget::Robot ? "robot" : "model") +
        ".remove " + model);
}

RobotModelState ModelViewerHost::robot_state(const std::string& model) {
    mods_.robot_models().mod_folder = save_slot_.folder();
    return mods_.robot_models().state_of(model);
}

void ModelViewerHost::export_robot(int type) {
    window_.dialogs().open_folder(
        window_.window(), std::nullopt,
        [this, type](const std::optional<std::string>& picked) {
            if (picked) {
                assets_.run_command("robot.gltf " + std::to_string(type) +
                                    " \"" + *picked + "\"");
            }
        },
        std::optional<std::string>("Export the robot as glTF"));
}

void ModelViewerHost::set_sidecar(const std::string& model,
                                  const mods::ModelSidecar& sidecar) {
    retroeng::Log::info("Edit", sidecar_write(model, sidecar));
}

bool ModelViewerHost::enhanced() {
    return view_.settings.look == Look::Enhanced;
}

void ModelViewerHost::use_enhanced() {
    view_.settings.look = Look::Enhanced;
    opener_.reload();
}

std::optional<std::string> ModelViewerHost::save_folder() const {
    return save_slot_.folder();
}

void ModelViewerHost::open_model(const std::string& model) {
    assets_.open_model(model);
}

}  // namespace skynet::editor
