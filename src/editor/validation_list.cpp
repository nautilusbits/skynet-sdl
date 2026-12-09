#include "editor/validation_list.h"

#include <exception>

#include "retroeng/core/log.h"
#include "editor/editor_clock.h"
#include "editor/editor_session.h"
#include "editor/mission_opener.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/trigger_graph.h"

namespace skynet::editor {

ValidationList::ValidationList(EditorSession& session, ShownLevel& shown,
                               Selection& selection, MissionOpener& opener)
    : session_(session), shown_(shown), selection_(selection), opener_(opener) {}

ValidationList::~ValidationList() = default;

bool ValidationList::open() const { return session_.doc() != nullptr; }

void ValidationList::refresh() {
    // The document as it is now, by identity: the document, its mission and
    // each layer's edit count, so any edit, undo or redo changes it.
    std::vector<const void*> state;
    if (session_.doc()) {
        state.push_back(session_.doc());
        state.push_back(session_.doc()->mission().get());
        for (const std::string& layer : session_.doc()->layers()) {
            const std::int64_t count =
                static_cast<std::int64_t>(session_.layer_version(layer));
            state.push_back(reinterpret_cast<const void*>(
                static_cast<std::intptr_t>(count + 1)));
        }
    }

    const std::int64_t now = now_ns();
    if (state != validated_state_) {
        // Changed: wait for a quiet moment (a drag changes the layer every
        // frame).
        validated_state_ = state;
        validation_due_ = now + 400'000'000;
        if (validation_.empty() && session_.doc()) {
            validation_due_ = now;
        }
    }

    if (validation_due_ < 0 || now < validation_due_ || !session_.doc()) {
        return;
    }
    validation_due_ = -1;

    if (!validator_ || validator_data_ != session_.data()) {
        validator_ = std::make_unique<Validator>(*session_.data());
        validator_data_ = session_.data();
    }
    try {
        validation_ = validator_->run(*session_.doc());
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", std::string("Validation: ") + e.what());
        validation_.clear();
    }
}

std::string ValidationList::summary() const {
    int errors = 0;
    int warnings = 0;
    int chains = 0;
    for (const ValidationRow& row : validation_) {
        if (row.level == ValidationLevel::Error) {
            ++errors;
        } else if (row.level == ValidationLevel::Warning) {
            ++warnings;
        }
        if (row.code == "graph") {
            ++chains;
        }
    }
    return std::to_string(errors) + " errors, " + std::to_string(warnings) +
           " warnings; this edit changes " + std::to_string(chains) + " trigger chains";
}

std::string ValidationList::label(const ValidationRow& row) {
    std::string label = row.instance;
    if (row.entity >= 0) {
        label += " @" + std::to_string(row.entity);
    }
    return label + "  " + row.text;
}

bool ValidationList::selected(const ValidationRow& row) const {
    return selection_.primary() && *selection_.primary() == row.item();
}

void ValidationList::pick(const ValidationRow& row) {
    selection_.select(row.item());
    if (row.entity >= 0) {
        opener_.fly_to(row.item());
    } else if (row.instance != shown_.instance() && session_.world() &&
               session_.world()->world().instance(row.instance) != nullptr) {
        opener_.show_next(row.instance);
    }
}

}  // namespace skynet::editor
