module;

#include <string>
#include <string_view>
#include <vector>

export module vortex.core:dialogue;

// The villagers' dialogue files (engine/docs/design/characters.md "Villagers and dialogue"): a tree of nodes, each with
// lines of text and at most 3 answers that lead to another node or end the talk.

export namespace vortex {

    struct DialogueAnswer {
        std::string text;
        int target = -1;              ///< the node index; -1 ends the dialogue
    };

    struct DialogueNode {
        std::string id;
        std::vector<std::string> lines;
        std::vector<DialogueAnswer> answers;
    };

    struct Dialogue {
        std::string name;             ///< the speaker
        std::vector<DialogueNode> nodes;   ///< nodes[0] is the start
    };

    inline constexpr size_t kMaxDialogueAnswers = 3;

    /**
     * @brief Reads a dialogue file: `name: <text>`; `@<node>` starts a node; `> <answer> -> <node>` is an answer (`end`
     * closes the talk); `#` starts a comment line; any other line is a line of text of the current node. False with the
     * first error (`line N: ...`): no name, no node, text before the first node, more than 3 answers, an answer without
     * `->`, a target that names no node, a node named twice.
     */
    bool ParseDialogue(std::string_view text, Dialogue& out, std::string& error);
}
