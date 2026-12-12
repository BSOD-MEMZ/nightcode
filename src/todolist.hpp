// NightCode - the todo_write tool's list model.
//
// DSH stores the todo list as session state (dsh-tool-todo: a `todo/write` event on
// the session log, rendered by the client as a checklist). NightCode has no session
// event log for tools, so the model here is the checklist itself plus the rendering
// both the chat panel and the tool result use.
//
// The rules the tool description promises are enforced here rather than in the
// agent loop: the call replaces the whole list, each item carries one of three
// statuses, and either at most one item or any number may be in_progress depending
// on the deployment's allowParallelInProgress setting.
#pragma once

#include <string>
#include <vector>

namespace nc {

enum class TodoStatus { Pending, InProgress, Completed };

struct TodoItem {
    std::string content;
    TodoStatus status = TodoStatus::Pending;
};

const char *todoStatusName(TodoStatus status);
bool todoStatusFromName(const std::string &name, TodoStatus &out);

// Validates and normalises a list. Returns false and fills `error` for an empty
// list, an empty item, an unknown status, or more than one in_progress item when
// parallel work is not allowed.
bool normaliseTodoList(const std::vector<TodoItem> &items, bool allowParallelInProgress,
                       std::vector<TodoItem> &out, std::string &error);

// The tool result DSH renders: the checklist as a Markdown task list, newest
// first-listed order preserved, plus a one-line count summary.
std::string renderTodoMarkdown(const std::vector<TodoItem> &items);
std::string renderTodoCounts(const std::vector<TodoItem> &items);

}  // namespace nc
