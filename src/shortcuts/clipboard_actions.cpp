#include "drawgui/shortcuts/clipboard_actions.h"

#include <optional>
#include <string>

#include "drawgui/shortcuts/chord.h"
#include "drawgui/widget/interaction.h"

namespace dg {

bool apply_clipboard_action(dg_action_id action_id, NodeId field,
                            const TextFieldEditContext& ctx) {
  if (action_id == DG_ACTION_SELECT_ALL) {
    return ctx.widgets.editor_select_all(ctx.tree, ctx.fonts, field);
  }

  if (action_id == DG_ACTION_UNDO) {
    return ctx.widgets.editor_undo(ctx.tree, ctx.fonts, field);
  }
  if (action_id == DG_ACTION_REDO || action_id == DG_ACTION_REDO_ALT) {
    return ctx.widgets.editor_redo(ctx.tree, ctx.fonts, field);
  }

  if (action_id == DG_ACTION_COPY || action_id == DG_ACTION_CUT) {
    const TextEditState* state = ctx.widgets.editor_state(field);
    if (state != nullptr && state->mask_char != 0) {
      return false;  // a masked (password) field never copies or cuts its text
    }
    const std::optional<TextSelection> selection =
        state != nullptr ? text_edit::selection(*state) : std::nullopt;
    // No active selection: a deliberate no-op, this file's own header
    // comment names why - the clipboard is left exactly as it was.
    if (!selection.has_value()) {
      return false;
    }
    const std::string& text = state->text;
    const std::string copied =
        text.substr(static_cast<std::size_t>(selection->start),
                    static_cast<std::size_t>(selection->end - selection->start));
    if (!ctx.manager.set_clipboard_text(copied)) {
      return false;
    }
    if (action_id == DG_ACTION_UNDO) {
      return ctx.widgets.editor_undo(ctx.tree, ctx.fonts, field);
    }
    if (action_id == DG_ACTION_REDO || action_id == DG_ACTION_REDO_ALT) {
      return ctx.widgets.editor_redo(ctx.tree, ctx.fonts, field);
    }

    if (action_id == DG_ACTION_COPY) {
      return true;
    }
    // Cut: the selection is still active in the model (copying it never
    // touched the model), so text_field_insert() with an empty
    // replacement deletes it through the exact same path a Backspace over
    // a selection already uses - not a second, parallel delete.
    return ctx.widgets.editor_insert(ctx.tree, ctx.fonts, field, "");
  }

  if (action_id == DG_ACTION_PASTE) {
    const std::string clipboard_text = ctx.manager.get_clipboard_text();
    return ctx.widgets.editor_insert(ctx.tree, ctx.fonts, field, clipboard_text);
  }

  return false;
}

std::optional<dg_action_id> clipboard_action_for(const KeyEvent& event) {
  if (event.action != KeyAction::kDown) {
    return std::nullopt;
  }
  const Chord chord{event.mods, event.logical_key};
  for (const ShortcutBinding& binding : all_shortcut_bindings()) {
    const dg_action_id id = binding.action_id;
    if (binding.chord == chord && (id == DG_ACTION_COPY || id == DG_ACTION_CUT ||
                                   id == DG_ACTION_PASTE || id == DG_ACTION_SELECT_ALL)) {
      return id;
    }
  }
  return std::nullopt;
}

bool apply_clipboard_key(const KeyEvent& event, NodeId editor, const TextFieldEditContext& ctx,
                         bool* changed) {
  if (changed != nullptr) {
    *changed = false;
  }
  const std::optional<dg_action_id> id = clipboard_action_for(event);
  if (!id.has_value() || !ctx.widgets.has(editor) ||
      !is_editable_text(ctx.widgets.at(editor).kind) || is_disabled(ctx.tree, editor)) {
    return false;
  }
  const bool done = apply_clipboard_action(*id, editor, ctx);
  if (changed != nullptr) {
    *changed = done && (*id == DG_ACTION_CUT || *id == DG_ACTION_PASTE);
  }
  return true;
}

}  // namespace dg
