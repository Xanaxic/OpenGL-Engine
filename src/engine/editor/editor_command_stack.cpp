#include "engine/editor/editor_command_stack.h"

#include <utility>

namespace engine::editor {

namespace {

const std::string& emptyLabel() {
    static const std::string kEmpty;
    return kEmpty;
}

}  // namespace

void EditorCommandStack::push(std::unique_ptr<IEditorCommand> command) {
    if (command == nullptr) {
        return;
    }

    redoStack_.clear();
    undoStack_.push_back(std::move(command));
    if (undoStack_.size() > kMaxHistory) {
        undoStack_.erase(undoStack_.begin());
    }
}

bool EditorCommandStack::canUndo() const {
    return !undoStack_.empty();
}

bool EditorCommandStack::canRedo() const {
    return !redoStack_.empty();
}

bool EditorCommandStack::undo() {
    if (!canUndo()) {
        return false;
    }

    std::unique_ptr<IEditorCommand> command = std::move(undoStack_.back());
    undoStack_.pop_back();
    if (!command->undo()) {
        undoStack_.push_back(std::move(command));
        return false;
    }

    redoStack_.push_back(std::move(command));
    return true;
}

bool EditorCommandStack::redo() {
    if (!canRedo()) {
        return false;
    }

    std::unique_ptr<IEditorCommand> command = std::move(redoStack_.back());
    redoStack_.pop_back();
    if (!command->redo()) {
        redoStack_.push_back(std::move(command));
        return false;
    }

    undoStack_.push_back(std::move(command));
    return true;
}

void EditorCommandStack::clear() {
    undoStack_.clear();
    redoStack_.clear();
}

const std::string& EditorCommandStack::undoLabel() const {
    return canUndo() ? undoStack_.back()->label() : emptyLabel();
}

const std::string& EditorCommandStack::redoLabel() const {
    return canRedo() ? redoStack_.back()->label() : emptyLabel();
}

}  // namespace engine::editor
