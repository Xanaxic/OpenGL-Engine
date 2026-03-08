#pragma once

#include <memory>
#include <string>
#include <vector>

namespace engine::editor {

class IEditorCommand {
public:
    virtual ~IEditorCommand() = default;

    virtual const std::string& label() const = 0;
    virtual bool undo() = 0;
    virtual bool redo() = 0;
};

class EditorCommandStack {
public:
    void push(std::unique_ptr<IEditorCommand> command);
    bool canUndo() const;
    bool canRedo() const;
    bool undo();
    bool redo();
    void clear();

    const std::string& undoLabel() const;
    const std::string& redoLabel() const;

private:
    static constexpr std::size_t kMaxHistory = 128;

    std::vector<std::unique_ptr<IEditorCommand>> undoStack_;
    std::vector<std::unique_ptr<IEditorCommand>> redoStack_;
};

}  // namespace engine::editor
