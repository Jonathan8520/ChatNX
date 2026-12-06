#!/bin/sh
# ============================================================================
#  Live checks of the free services ChatNX uses: the ones run.sh cannot make.
#
#  They catch DRIFT, the breakage no offline test or compiler sees: a free
#  model now asking for an account, an endpoint moving, a changed answer
#  format. All anonymous, like the app: no account, no key, no token.
#
#  Usage:  sh tests/run_live.sh
#
#  The same checks run every 6 hours on GitHub (.github/workflows/
#  service-monitor.yml) and open an issue when one fails; the code is in
#  scripts/service-check.py. Exits 1 if a check FAILs. LIMITED (HTTP 429,
#  Pollinations 402) means a free limit was reached from this connection,
#  not an outage.
# ============================================================================
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
PY=$(command -v python3 || command -v python) || { echo "error: needs Python 3" >&2; exit 2; }
exec "$PY" "$ROOT/scripts/service-check.py" --retry-delay 10 "$@"
