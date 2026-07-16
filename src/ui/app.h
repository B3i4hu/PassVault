#pragma once

#include "../core/vault.h"

#include <memory>
#include <set>
#include <string>

namespace passvault::ui {

// Application state machine:
//   Unlock → Browse → EditEntry → Browse ...
//   Browse → Lock → Unlock (re-enter password)
//   FirstRun → Browse (new vault)

enum class AppState {
    FirstRun,       // brand-new vault creation dialog
    Unlock,         // ask for master password
    Browse,         // main list + detail view
    EditEntry,      // modal: editing an entry
    ConfirmDelete,  // modal: confirm deletion
};

// Modal payload for EditEntry.
struct EditEntryPayload {
    bool is_new = true;
    passvault::core::Entry entry;
};

class App {
public:
    App();
    ~App();
    int run();

private:
    void render_frame();
    void render_unlock();
    void render_first_run();
    void render_browse();
    void render_edit_entry();
    void render_confirm_delete();
    void render_toolbar();

    void lock();
    void open_vault(const std::wstring& path, const passvault::core::SecureString& pw);
    void create_vault(const std::wstring& path, const passvault::core::SecureString& pw);

    // ImGui input characters typed this frame, used for "Enter unlocks" behavior.
    void handle_shortcuts();

    // Win32 common dialogs must NOT be called during ImGui frame building
    // (they pump messages that corrupt ImGui state). Defer them to here.
    void process_pending_action();

    // State
    AppState state_ = AppState::FirstRun;
    AppState previous_state_ = AppState::FirstRun;
    std::unique_ptr<passvault::core::Vault> vault_;
    std::wstring vault_path_;
    char password_buf_[256] = {};
    char password_buf2_[256] = {};
    char search_buf_[256] = {};
    int  selected_index_ = -1;
    bool password_wrong_ = false;

    int  unlock_attempts_ = 0;
    bool show_new_password_ = false;

    EditEntryPayload edit_payload_;
    int  delete_index_ = -1;
    // Persistent edit buffers — initialized on entering EditEntry, written back on OK.
    char edit_name_[256] = {};
    char edit_user_[256] = {};
    char edit_url_[512] = {};
    char edit_notes_[2048] = {};
    char edit_pw_[1024] = {};

    // Set true by Ctrl+F shortcut; consumed on next Browse render.
    bool focus_search_next_frame_ = false;

    // Clipboard timer (seconds remaining before clear). 0 = inactive.
    double clipboard_clear_at_ = 0.0;
    std::string clipboard_content_;

    // Batch selection for delete.
    std::set<std::string> checked_ids_;

    // Entry ID whose password is currently visible in the table (empty = none).
    std::string visible_pw_id_;

    // Auto-lock: idle timer (seconds since last input).
    double last_input_time_ = 0.0;
    static constexpr double kAutoLockSeconds = 300.0;  // 5 min

    // Deferred Win32 dialog action (set by button callbacks, processed after frame).
    enum class PendingAction { None, OpenVault, NewVault, Lock };
    PendingAction pending_action_ = PendingAction::None;
};

} // namespace passvault::ui
