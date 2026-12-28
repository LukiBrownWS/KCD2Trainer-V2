// The menu's building blocks, laid out like BSP's: rounded cards in two columns, rows with a title and a
// small description on the left and the control on the right. Every switch, value and action goes through
// the functions of render/hotkeys, so the menu, the key binds and the quick bar do the same thing.
#pragma once
#include <imgui.h>

#include <string>

#include "render/hotkeys.hpp"

namespace kt::render {

struct RowContext {
    LiveOptions* options = nullptr;
    IGameActions* actions = nullptr;
    GameActionsView view;     // this frame's
    std::string* error = nullptr;
    std::string* binding = nullptr;  // the id waiting for a key ("" = none)
    // The ESP provider is not usable (a KCD:MP session, no data yet): the rows that need it (option_needs_esp)
    // are greyed out, each with the short status "niedostępne". The reason is on the Status page, never next
    // to the row (UI-1).
    bool esp_unavailable = false;
};

bool begin_card(const char* title, const char* status = nullptr);  // false = collapsed; always call end_card()
void end_card();
bool begin_columns(const char* id);  // two columns; next_column() before each, ImGui::EndTable() after
void next_column();

// The short status that sits in front of a control that cannot be used: call right after row_text(), whose
// control_width must include unavailable_width().
float unavailable_width();  // in units of the UI scale
void unavailable_label();
void unavailable_note();    // inside a card whose controls are all greyed out: one "niedostępne" line
bool switch_control(const char* id, bool on, bool enabled = true);  // true = clicked
void row_text(const char* title, const char* note, float control_width);  // then the control, then row_end()
void row_end();

void option_row(RowContext& c, const char* id);        // any kind; "<id>.colour" is drawn next to its switch
void toggle_row(RowContext& c, PlayerToggle t);        // a game toggle, with its value
void action_row(RowContext& c, ActionKind k, const char* note, const char* button);
// A one-shot action with a value (SP-4 super jump): a force slider (1..40) next to the button. The value
// persists in the options under "<action_id>#"; the button submits it. A key bind submits 0 (the default).
void value_action_row(RowContext& c, ActionKind k, const char* note, const char* button);
bool button_row(const char* title, const char* note, const char* button);
void key_row(RowContext& c, const char* id);           // an option holding a key
void bind_row(RowContext& c, const char* id, const char* title);  // the key bound to a switch or an action
void any_row(RowContext& c, const std::string& id);    // whichever of the above fits
bool can_show(const std::string& id);

}  // namespace kt::render
