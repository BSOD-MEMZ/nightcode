#include "todolist.hpp"

namespace nc {
namespace {

std::string trim(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\n' ||
                           text[begin] == '\r')) {
        ++begin;
    }
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                           text[end - 1] == '\n' || text[end - 1] == '\r')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

}  // namespace

const char *todoStatusName(TodoStatus status) {
    switch (status) {
        case TodoStatus::InProgress: return "in_progress";
        case TodoStatus::Completed: return "completed";
        case TodoStatus::Pending:
        default: return "pending";
    }
}

bool todoStatusFromName(const std::string &name, TodoStatus &out) {
    if (name == "pending") {
        out = TodoStatus::Pending;
        return true;
    }
    if (name == "in_progress") {
        out = TodoStatus::InProgress;
        return true;
    }
    if (name == "completed") {
        out = TodoStatus::Completed;
        return true;
    }
    return false;
}

bool normaliseTodoList(const std::vector<TodoItem> &items, bool allowParallelInProgress,
                       std::vector<TodoItem> &out, std::string &error) {
    out.clear();
    error.clear();
    if (items.empty()) {
        error = "the todo list is empty; pass at least one item";
        return false;
    }
    int inProgress = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        TodoItem item = items[i];
        item.content = trim(item.content);
        if (item.content.empty()) {
            error = "todo item " + std::to_string(i + 1) + " has no content";
            return false;
        }
        if (item.status == TodoStatus::InProgress) ++inProgress;
        out.push_back(std::move(item));
    }
    if (!allowParallelInProgress && inProgress > 1) {
        error = "only one item may be in_progress; this deployment does not allow parallel "
                "work";
        return false;
    }
    return true;
}

std::string renderTodoMarkdown(const std::vector<TodoItem> &items) {
    std::string out;
    for (const TodoItem &item : items) {
        switch (item.status) {
            case TodoStatus::Completed: out += "- ~~" + item.content + "~~"; break;
            case TodoStatus::InProgress: out += "- " + item.content + "  _(in progress)_"; break;
            case TodoStatus::Pending:
            default: out += "- " + item.content; break;
        }
        out += '\n';
    }
    if (!out.empty()) out.pop_back();
    return out;
}

std::string renderTodoCounts(const std::vector<TodoItem> &items) {
    int pending = 0;
    int inProgress = 0;
    int completed = 0;
    for (const TodoItem &item : items) {
        switch (item.status) {
            case TodoStatus::Completed: ++completed; break;
            case TodoStatus::InProgress: ++inProgress; break;
            default: ++pending; break;
        }
    }
    // dsh-tool-todo's own render string, reproduced so the tool result reads the
    // same as the reference implementation's.
    return "Updated todo list: " + std::to_string(pending) + " pending, " +
           std::to_string(inProgress) + " in progress, " + std::to_string(completed) +
           " completed.";
}

}  // namespace nc
