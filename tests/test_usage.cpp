// Reading the metering breakdown. The shape here is taken from a real
// /metering/usage response: the "usage" object mixes per-resource objects with
// three plain numbers (monthlyChargesApplied, allowanceUsed, total), and Puter
// does not return the keys in a stable order.
#include "check.h"
#include "suites.h"
#include "usage.h"
#include <string>

using check::is;

static const UsageEntry* find(const std::vector<UsageEntry>& v, const std::string& name) {
    for (const UsageEntry& e : v) if (e.name == name) return &e;
    return nullptr;
}

static bool has(const std::vector<UsageEntry>& v, const std::string& name) {
    return find(v, name) != nullptr;
}

int run_usage() {
    check::reset();

    check::section("scalars are not resources");
    {
        // Abridged from a real payload, keeping the interleaving that broke the
        // old parser: each scalar sits immediately before a resource object.
        const std::string json = R"({"usage":{)"
            R"("openai:gpt-5:prompt_tokens":{"units":63,"cost":0.63,"count":3},)"
            R"("monthlyChargesApplied":1,)"
            R"("openrouter:gpt-5:prompt":{"count":1,"cost":0,"units":21},)"
            R"("allowanceUsed":67.60994376139641,)"
            R"("storage:write:ops":{"units":2,"count":1,"cost":0.02},)"
            R"("total":67.60994376139641)"
            R"(},"appTotals":{"os-global":{"count":35,"total":0.06}},)"
            R"("allowanceInfo":{"remaining":932.39,"monthUsageAllowance":1000,"unit":"credits"}})";
        std::vector<UsageEntry> rows = parseUsageBreakdown(json);

        is("only the three real resources are rows", rows.size() == 3, std::to_string(rows.size()));
        is("monthlyChargesApplied is not a row", !has(rows, "monthlyChargesApplied"));
        is("allowanceUsed is not a row", !has(rows, "allowanceUsed"));
        is("total is not a row", !has(rows, "total"));

        // The old parser gave each scalar the NEXT object's figures and then
        // skipped that object, so these two resources disappeared entirely.
        is("the resource after a scalar survives", has(rows, "openrouter:gpt-5:prompt"));
        is("the resource after the second scalar survives", has(rows, "storage:write:ops"));
    }

    check::section("figures land on the right row");
    {
        const std::string json = R"({"usage":{)"
            R"("monthlyChargesApplied":1,)"
            R"("openrouter:gpt-5:prompt":{"count":7,"cost":1.25,"units":21})"
            R"(}})";
        std::vector<UsageEntry> rows = parseUsageBreakdown(json);
        is("one row", rows.size() == 1, std::to_string(rows.size()));
        const UsageEntry* e = find(rows, "openrouter:gpt-5:prompt");
        is("cost read", e && e->cost > 1.24 && e->cost < 1.26, e ? std::to_string(e->cost) : "-");
        is("count read", e && e->count == 7, e ? std::to_string(e->count) : "-");
        is("units read", e && e->units == 21, e ? std::to_string(e->units) : "-");
    }

    check::section("field order inside an object does not matter");
    {
        // Puter emits {cost,count,units} in whatever order it likes.
        const std::string a = R"({"usage":{"x":{"units":5,"cost":1.5,"count":2}}})";
        const std::string b = R"({"usage":{"x":{"cost":1.5,"count":2,"units":5}}})";
        const std::string c = R"({"usage":{"x":{"count":2,"units":5,"cost":1.5}}})";
        bool same = true;
        for (const std::string& j : {a, b, c}) {
            std::vector<UsageEntry> r = parseUsageBreakdown(j);
            if (r.size() != 1 || r[0].units != 5 || r[0].count != 2
                || r[0].cost < 1.49 || r[0].cost > 1.51) same = false;
        }
        is("all three orderings parse identically", same);
    }

    check::section("names with colons and dots survive");
    {
        const std::string json =
            R"({"usage":{"gemini:gemini-2_dot_5-flash-image:output:image":{"units":1290,"cost":77.4,"count":1}}})";
        std::vector<UsageEntry> rows = parseUsageBreakdown(json);
        is("full key kept as the name",
           rows.size() == 1 && rows[0].name == "gemini:gemini-2_dot_5-flash-image:output:image",
           rows.empty() ? "-" : rows[0].name);
    }

    check::section("malformed or absent input yields nothing, never a crash");
    {
        is("empty document", parseUsageBreakdown("{}").empty());
        is("no usage object", parseUsageBreakdown(R"({"allowanceInfo":{"remaining":1}})").empty());
        is("unterminated usage block", parseUsageBreakdown(R"({"usage":{"x":{"cost":1)").empty());
        is("empty usage block", parseUsageBreakdown(R"({"usage":{}})").empty());
        is("garbage", parseUsageBreakdown("not json at all").empty());
        // A missing field reads as zero rather than dropping the row.
        std::vector<UsageEntry> rows = parseUsageBreakdown(R"({"usage":{"x":{"cost":2}}})");
        is("row kept when count/units are absent",
           rows.size() == 1 && rows[0].count == 0 && rows[0].units == 0);
    }

    return check::report("usage");
}
