// The remembered ranges as text, and which save is loaded. No game or Windows in here: tests/tests.cpp runs it.
#pragma once
#include "logic.h"
#include <charconv>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// One line per machine, tab-separated: save, machine, forward, reverse. Ranges are 1-based as on the keys, "-" is a
// reverse that is not set.
class Memory {
public:
    void parse(std::string_view text) {
        map_.clear();
        while (!text.empty()) {
            std::string_view line = cut(text, '\n');
            if (line.ends_with('\r')) line.remove_suffix(1);
            if (line.starts_with('#')) continue;
            const std::string_view save = cut(line, '\t'), machine = cut(line, '\t'), f = cut(line, '\t'), r = line;
            const auto forward = number(f);
            const auto reverse = r == "-" ? std::optional<int>(-1) : number(r);
            if (save.empty() || machine.empty() || !forward || !reverse) continue;
            set(save, machine, {*forward, *reverse});
        }
    }
    std::string write() const {
        std::string s = "# Directional Ranges memory 1\n";
        for (const auto& [key, r] : map_)
            s += key.first + '\t' + key.second + '\t' + std::to_string(r.forward + 1) + '\t'
               + (r.reverse >= 0 ? std::to_string(r.reverse + 1) : std::string("-")) + '\n';
        return s;
    }
    std::optional<Ranges> get(std::string_view save, std::string_view machine) const {
        const auto it = map_.find({std::string(save), std::string(machine)});
        return it == map_.end() ? std::nullopt : std::optional<Ranges>(it->second);
    }
    void set(std::string_view save, std::string_view machine, Ranges r) {
        map_[{std::string(save), std::string(machine)}] = r;
    }
    // Moves a new game's entries to the save it was written to. Entries an older, deleted save of that name left go.
    void adopt(std::string_view from, std::string_view to) {
        if (from == to) return;
        std::map<std::string, Ranges> moved;
        for (const auto& [key, r] : map_) if (key.first == from) moved[key.second] = r;
        forget(from);
        forget(to);
        for (const auto& [machine, r] : moved) set(to, machine, r);
    }
    void forget(std::string_view save) {
        std::erase_if(map_, [save](const auto& entry) { return entry.first.first == save; });
    }

private:
    // Takes the text before the next `at` off the front of s.
    static std::string_view cut(std::string_view& s, char at) {
        const size_t n = s.find(at);
        const std::string_view head = s.substr(0, n);
        s = n == std::string_view::npos ? std::string_view() : s.substr(n + 1);
        return head;
    }
    // "3" -> 2; nothing for text, 0 or more than the game could have
    static std::optional<int> number(std::string_view s) {
        int v = 0;
        const auto [end, err] = std::from_chars(s.data(), s.data() + s.size(), v);
        if (err != std::errc() || end != s.data() + s.size() || v < 1 || v > 99) return std::nullopt;
        return v - 1;
    }
    std::map<std::pair<std::string, std::string>, Ranges> map_;
};

// Follows the game's log to know which save is being played. "save: loaded ... from <path>" comes just before the
// line "site '...' loaded in"; a new game has no such line until it is written the first time.
class SaveTracker {
public:
    static constexpr std::string_view kUnknown = "(unknown)", kNew = "(new)";
    void feed(std::string_view text) {
        for (char c : text) {
            if (c != '\n') { line_ += c; continue; }
            read(line_);
            line_.clear();
        }
    }
    const std::string& name() const { return name_; }        // "valley.2.save", "(new)" or "(unknown)"
    int sites() const { return sites_; }                      // how many sites were loaded so far

private:
    void read(std::string_view line) {
        if (line.starts_with("save: loaded at tick ")) loading_ = saveIn(line);
        else if (line.starts_with("save: wrote ")) { if (auto s = saveIn(line); !s.empty()) name_ = s; }
        else if (line.starts_with("site '") && line.find("' loaded in ") != std::string_view::npos) {
            name_ = loading_.empty() ? std::string(kNew) : loading_;
            loading_.clear();
            sites_++;
        }
    }
    static std::string saveIn(std::string_view line) {
        constexpr std::string_view kDir = "/saves/", kEnd = ".save";
        const size_t dir = line.rfind(kDir);
        if (dir == std::string_view::npos) return {};
        const size_t name = dir + kDir.size(), end = line.find(kEnd, name);
        return end == std::string_view::npos ? std::string() : std::string(line.substr(name, end + kEnd.size() - name));
    }
    std::string line_, loading_, name_{kUnknown};
    int sites_ = 0;
};

// Reads new log text and keeps the memory in step: a new game's ranges go to the save it is written to, and those of a
// new game that was never written are dropped. True when the memory changed.
inline bool followLog(std::string_view text, SaveTracker& tracker, Memory& memory) {
    bool changed = false;
    while (!text.empty()) {                                  // line by line: one read can hold a write and the menu
        const size_t n = text.find('\n');
        const std::string_view piece = text.substr(0, n == std::string_view::npos ? n : n + 1);
        text.remove_prefix(piece.size());
        const std::string before = tracker.name();
        const int sites = tracker.sites();
        tracker.feed(piece);
        if (tracker.sites() != sites) {
            if (before == SaveTracker::kNew) { memory.forget(SaveTracker::kNew); changed = true; }
        } else if (before == SaveTracker::kNew && tracker.name() != before) {
            memory.adopt(before, tracker.name());
            changed = true;
        }
    }
    return changed;
}
