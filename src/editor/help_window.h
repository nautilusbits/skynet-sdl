#pragma once

// Help (F1, Help > Keys): one page at a time.
//
//   F1 over an item with help  -> the item: its tooltip, then Technical
//   F1 over a panel elsewhere  -> the panel: what it is for, every item
//   F1 anywhere else, the menu -> the keys (editor_keys' rows)

#include <optional>

#include "editor/help_tips.h"

namespace skynet::editor {

class HelpWindow {
public:
    void draw();

    /// The keys page.
    void open();
    /// The page of an item or a panel.
    void open(const HelpSubject& subject);

private:
    void item_page(const HelpSubject& subject);
    void panel_page(HelpPanel panel);
    void keys_page();
    /// An item's DOS meaning, collapsed.
    static void technical(const ItemHelp& item);

    bool shown_ = false;
    /// None: the keys page.
    std::optional<HelpSubject> subject_;
    /// The page changed: scrolled back to its top.
    bool turned_ = false;
};

}  // namespace skynet::editor
