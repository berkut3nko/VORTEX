module;

#include <format>
#include <string>
#include <string_view>
#include <vector>

module vortex.core;

namespace vortex {

    namespace {
        std::string_view Trim(std::string_view s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
            return s;
        }
    }

    bool ParseDialogue(std::string_view text, Dialogue& out, std::string& error) {
        out = Dialogue{};
        struct Pending {
            size_t node, answer;
            std::string target;
            int line;
        };
        std::vector<Pending> pending;
        int lineNo = 0;
        while (!text.empty()) {
            const size_t end = text.find('\n');
            std::string_view line = Trim(text.substr(0, end));
            text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            ++lineNo;
            if (line.empty() || line.front() == '#') continue;
            if (line.starts_with("name:")) {
                out.name = std::string(Trim(line.substr(5)));
                continue;
            }
            if (line.front() == '@') {
                const std::string id(Trim(line.substr(1)));
                for (const DialogueNode& n : out.nodes)
                    if (n.id == id) {
                        error = std::format("line {}: node '{}' is named twice", lineNo, id);
                        return false;
                    }
                out.nodes.push_back({id, {}, {}});
                continue;
            }
            if (out.nodes.empty()) {
                error = std::format("line {}: text before the first node", lineNo);
                return false;
            }
            DialogueNode& node = out.nodes.back();
            if (line.front() == '>') {
                const size_t arrow = line.rfind("->");
                if (arrow == std::string_view::npos) {
                    error = std::format("line {}: an answer without '->'", lineNo);
                    return false;
                }
                if (node.answers.size() >= kMaxDialogueAnswers) {
                    error = std::format("line {}: node '{}' has more than {} answers", lineNo, node.id, kMaxDialogueAnswers);
                    return false;
                }
                node.answers.push_back({std::string(Trim(line.substr(1, arrow - 1))), -1});
                pending.push_back({out.nodes.size() - 1, node.answers.size() - 1, std::string(Trim(line.substr(arrow + 2))), lineNo});
                continue;
            }
            node.lines.emplace_back(line);
        }
        if (out.name.empty()) {
            error = "no 'name:' line";
            return false;
        }
        if (out.nodes.empty()) {
            error = "no node";
            return false;
        }
        for (const Pending& p : pending) {
            if (p.target == "end") continue;
            int found = -1;
            for (size_t i = 0; i < out.nodes.size(); ++i)
                if (out.nodes[i].id == p.target) found = static_cast<int>(i);
            if (found < 0) {
                error = std::format("line {}: the answer leads to '{}', which names no node", p.line, p.target);
                return false;
            }
            out.nodes[p.node].answers[p.answer].target = found;
        }
        return true;
    }
}
