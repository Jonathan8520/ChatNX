#include "usage.h"
#include "json.h"

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

// Index just past the value starting at `v`, or npos if it is malformed.
// Handles the three value shapes this payload uses: object, string, number.
size_t endOfValue(const std::string& s, size_t v) {
    if (v >= s.size()) return std::string::npos;
    if (s[v] == '{') {
        int depth = 0;
        for (size_t i = v; i < s.size(); ++i) {
            if (s[i] == '{') ++depth;
            else if (s[i] == '}' && --depth == 0) return i + 1;
        }
        return std::string::npos;
    }
    if (s[v] == '"') {
        for (size_t i = v + 1; i < s.size(); ++i) {
            if (s[i] == '\\') { ++i; continue; }
            if (s[i] == '"') return i + 1;
        }
        return std::string::npos;
    }
    // Number, true/false/null: runs until the separator.
    size_t i = v;
    while (i < s.size() && s[i] != ',' && s[i] != '}') ++i;
    return i;
}

}  // namespace

std::vector<UsageEntry> parseUsageBreakdown(const std::string& json) {
    std::vector<UsageEntry> out;

    const std::string marker = "\"usage\":{";
    size_t up = json.find(marker);
    if (up == std::string::npos) return out;

    size_t blockStart = up + marker.size() - 1;   // the '{' itself
    size_t blockEnd = endOfValue(json, blockStart);
    if (blockEnd == std::string::npos) return out;
    const std::string block = json.substr(blockStart, blockEnd - blockStart);

    size_t p = 1;   // past the block's own '{'
    while (p < block.size()) {
        size_t k1 = block.find('"', p);
        if (k1 == std::string::npos) break;
        size_t k2 = k1 + 1;
        while (k2 < block.size() && block[k2] != '"') {
            if (block[k2] == '\\') ++k2;
            ++k2;
        }
        if (k2 >= block.size()) break;

        size_t colon = block.find(':', k2 + 1);
        if (colon == std::string::npos) break;
        size_t v = colon + 1;
        while (v < block.size() && isSpace(block[v])) ++v;

        size_t after = endOfValue(block, v);
        if (after == std::string::npos) break;

        // Only object values are resources; the scalars are totals belonging to
        // the quota card above, not rows in this table.
        if (block[v] == '{') {
            UsageEntry e;
            e.name = block.substr(k1 + 1, k2 - k1 - 1);
            const std::string obj = block.substr(v, after - v);
            e.cost  = jsonNumberAfter(obj, "cost");
            e.count = (long)jsonNumberAfter(obj, "count");
            e.units = (long)jsonNumberAfter(obj, "units");
            out.push_back(std::move(e));
        }
        p = after;
    }
    return out;
}
