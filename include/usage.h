#pragma once
#include "types.h"
#include <string>
#include <vector>

// ============================================================================
//  METERING BREAKDOWN — reading Puter's /metering/usage payload.
//  Pure logic, no I/O, so tests/ covers it on the host.
// ============================================================================

// Extracts the per-resource rows from the "usage" object: keys look like
// "provider:model:type" and map to {cost, count, units}.
//
// The catch, and the reason this is not a two-line scan: that object also holds
// three PLAIN NUMBERS among the objects — monthlyChargesApplied, allowanceUsed
// and total. A parser that answers "the next '{' after the key" hands each of
// those the following resource's figures and then skips past it, so the screen
// showed three rows of nonsense while three real resources vanished. Which ones
// vanished changed between refreshes, because Puter does not return the keys in
// a stable order. Scalars are skipped here, and only real objects become rows.
std::vector<UsageEntry> parseUsageBreakdown(const std::string& json);
