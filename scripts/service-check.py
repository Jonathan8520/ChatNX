#!/usr/bin/env python3
"""Live checks of the free services ChatNX depends on, all anonymous.

    python3 scripts/service-check.py                 # run the checks, print them
    python3 scripts/service-check.py --report r.json # ...and save the results
    python3 scripts/service-check.py --update-issue r.json [--dry-run]
                                                     # open/comment/close the
                                                     # GitHub issue (uses gh)

Runs the same five checks as the GitHub workflow (.github/workflows/
service-monitor.yml) and tests/run_live.sh:

  chat         Kilo Gateway, kilo-auto/free, the app's request body
  catalog      Kilo GET /models: free models, a free one that reads images
  vision       a small PNG with text to the vision model the app would pick
  image        Pollinations, a 256x256 picture
  dictation    OVHcloud Whisper, one second of silence as WAV

Each check ends OK, LIMITED or FAIL. Shared runner IPs hit the free limits,
which are not outages: 429 (and Pollinations' 402) are LIMITED. FAIL is
401/403, a free model asking for an account, no free (vision) model, 404,
a wrong content type, a DNS/TLS failure, a 4xx that means the API changed,
or a 5xx/timeout still there after one retry --retry-delay seconds later.
The exit status is 1 if any check FAILs.

URLs and model IDs are read from include/constants.h, so the checks follow
the app. Standard library only.
"""
import argparse
import base64
import datetime
import json
import os
import re
import socket
import ssl
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LABEL = "service-down"
MARK = "<!-- service-check failing: {} -->"


# ---- constants.h ---------------------------------------------------------------

def read_constants():
    text = open(os.path.join(ROOT, "include", "constants.h"), encoding="utf-8").read()
    consts = {}
    # inline constexpr const char* NAME = "a" "b";   (may span lines)
    for m in re.finditer(r'constexpr\s+const\s+char\s*\*\s*(\w+)\s*=\s*((?:\s*"[^"]*")+)\s*;', text):
        consts[m.group(1)] = "".join(re.findall(r'"([^"]*)"', m.group(2)))
    for need in ("KILO_CHAT_URL", "KILO_MODELS_URL", "TEXT_MODEL_AUTO", "VISION_MODEL_FALLBACK",
                 "POLLINATIONS_IMAGE_URL", "OVH_STT_URL", "OVH_STT_FALLBACK_URL", "OVH_STT_MODEL"):
        if need not in consts:
            sys.exit(f"service-check: {need} not found in include/constants.h")
    return consts


# ---- HTTP ------------------------------------------------------------------------

class Reply:
    def __init__(self, status=0, headers=None, body=b"", error=""):
        self.status, self.headers, self.body, self.error = status, headers or {}, body, error

    def text(self, limit=300):
        return self.body[:limit * 4].decode("utf-8", "replace")[:limit]

    def content_type(self):
        return self.headers.get("content-type", "").split(";")[0].strip().lower()


def http(method, url, body=None, headers=None, timeout=90):
    req = urllib.request.Request(url, data=body, method=method, headers=dict(headers or {}))
    req.add_header("User-Agent", "ChatNX-service-check")
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return Reply(r.status, {k.lower(): v for k, v in r.headers.items()}, r.read())
    except urllib.error.HTTPError as e:
        return Reply(e.code, {k.lower(): v for k, v in e.headers.items()}, e.read() or b"")
    except (socket.timeout, TimeoutError):
        return Reply(error="timeout")
    except urllib.error.URLError as e:
        reason = e.reason
        if isinstance(reason, (socket.timeout, TimeoutError)):
            return Reply(error="timeout")
        if isinstance(reason, socket.gaierror):
            return Reply(error=f"DNS: {reason}")
        if isinstance(reason, ssl.SSLError):
            return Reply(error=f"TLS: {reason}")
        return Reply(error=f"connection: {reason}")
    except (ssl.SSLError, ConnectionError, OSError) as e:
        return Reply(error=f"connection: {e}")


# ---- Results ---------------------------------------------------------------------

class Result:
    def __init__(self, name, state, reply=None, note=""):
        self.name, self.state, self.note = name, state, note
        self.status = reply.status if reply else 0
        self.excerpt = (reply.error or reply.text()) if reply else ""

    def as_dict(self):
        return {"check": self.name, "state": self.state, "http": self.status,
                "note": self.note, "response": self.excerpt}


def transient(reply):
    # Worth one more try: timeouts, dropped connections, 5xx. DNS and TLS
    # failures are not (the name or the certificate changed).
    return reply.error == "timeout" or reply.error.startswith("connection") or reply.status >= 500


def classify(name, reply, limited=(429,), ok=(200,)):
    """The plan's table, for any reply that is not a success."""
    if reply.status in limited:
        return Result(name, "LIMITED", reply, "free limit reached (shared IP), not an outage")
    if reply.error:
        return Result(name, "FAIL", reply, reply.error)
    if reply.status in (401, 403):
        return Result(name, "FAIL", reply, "the anonymous access was refused")
    if reply.status == 404:
        return Result(name, "FAIL", reply, "endpoint not found")
    if reply.status >= 500:
        return Result(name, "FAIL", reply, "server error, still there after a retry")
    return Result(name, "FAIL", reply, f"unexpected HTTP {reply.status}")


def with_retry(call, delay):
    reply = call()
    if transient(reply):
        print(f"      ({reply.error or reply.status}, retrying in {delay} s)", flush=True)
        time.sleep(delay)
        reply = call()
    return reply


# ---- Fixtures --------------------------------------------------------------------

DIGITS = {  # 5x7
    "2": ["01110", "10001", "00001", "00010", "00100", "01000", "11111"],
    "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
    "8": ["01110", "10001", "10001", "01110", "10001", "10001", "01110"],
}


def png_with_text(text="2048", scale=8):
    """A black-on-white grayscale PNG of `text` in a 5x7 block font."""
    w = (len(text) * 6 + 1) * scale
    h = 9 * scale
    rows = []
    for y in range(h):
        row = bytearray([0])  # filter: none
        gy = y // scale - 1
        for x in range(w):
            gx = x // scale - 1
            ch, col = divmod(gx, 6) if gx >= 0 else (-1, 0)
            on = 0 <= gy < 7 and 0 <= ch < len(text) and col < 5 and DIGITS[text[ch]][gy][col] == "1"
            row.append(0 if on else 255)
        rows.append(bytes(row))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))


def silent_wav(seconds=1, rate=16000):
    data = b"\x00\x00" * (rate * seconds)
    return (b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE"
            + b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
            + b"data" + struct.pack("<I", len(data)) + data)


def chat_body(model, content):
    # The shape of buildChatBody() in source/kilo.cpp.
    return json.dumps({
        "model": model,
        "messages": [
            {"role": "system", "content": "You are ChatNX, an assistant running on a Nintendo Switch."},
            {"role": "user", "content": content},
        ],
        "max_tokens": 2000, "reasoning": {"effort": "low"}, "include_reasoning": False, "temperature": 0.4,
    }).encode()


def answer_text(reply):
    try:
        msg = json.loads(reply.body)["choices"][0]["message"]
    except (ValueError, KeyError, IndexError, TypeError):
        return None
    content = msg.get("content")
    if isinstance(content, list):
        content = "".join(p.get("text", "") for p in content if isinstance(p, dict))
    return (content or "").strip()


def paid_model_refusal(reply):
    return b"PAID_MODEL_AUTH_REQUIRED" in reply.body


# ---- Checks ----------------------------------------------------------------------

def check_chat(c, delay):
    def call():
        return http("POST", c["KILO_CHAT_URL"], chat_body(c["TEXT_MODEL_AUTO"], "Reply with the single word OK"),
                    {"Content-Type": "application/json; charset=utf-8"})
    reply = with_retry(call, delay)
    if reply.status == 200 and not answer_text(reply):
        reply = call()   # one retry: the free router sometimes answers empty
    if reply.status == 200:
        text = answer_text(reply)
        if text:
            return Result("chat", "OK", reply, f"answered {text[:40]!r}")
        return Result("chat", "FAIL", reply, "empty answer twice")
    if paid_model_refusal(reply):
        return Result("chat", "FAIL", reply, "the free model asks for an account (PAID_MODEL_AUTH_REQUIRED)")
    return classify("chat", reply)


def check_catalog(c, delay, found):
    reply = with_retry(lambda: http("GET", c["KILO_MODELS_URL"]), delay)
    if reply.status != 200:
        return classify("catalog", reply)
    if reply.content_type() != "application/json":
        return Result("catalog", "FAIL", reply, f"content type {reply.content_type() or 'missing'}")
    try:
        data = json.loads(reply.body)["data"]
    except (ValueError, KeyError, TypeError):
        return Result("catalog", "FAIL", reply, "not the expected JSON")
    free = [m for m in data if isinstance(m, dict) and m.get("isFree") is True]
    ids = {m.get("id") for m in free}
    vision = [m.get("id") for m in free
              if not str(m.get("id", "")).startswith("kilo-auto/")
              and "image" in ((m.get("architecture") or {}).get("input_modalities") or [])]
    found["vision"] = vision
    if not free:
        return Result("catalog", "FAIL", reply, "no free model listed")
    if c["TEXT_MODEL_AUTO"] not in ids:
        return Result("catalog", "FAIL", reply, f"{c['TEXT_MODEL_AUTO']} is gone")
    if not vision:
        return Result("catalog", "FAIL", reply, "no free model reads images")
    return Result("catalog", "OK", reply, f"{len(free)} free, {len(vision)} read images")


def vision_model(c, vision):
    # As visionCandidates() in source/catalog.cpp: the tested model first,
    # the unpredictable openrouter/free router last.
    if c["VISION_MODEL_FALLBACK"] in vision:
        return c["VISION_MODEL_FALLBACK"]
    others = [v for v in vision if v != "openrouter/free"]
    return (others or vision or [c["VISION_MODEL_FALLBACK"]])[0]


def check_vision(c, delay, found):
    model = vision_model(c, found.get("vision") or [])
    url = "data:image/png;base64," + base64.b64encode(png_with_text()).decode()
    body = json.loads(chat_body(model, ""))
    body["messages"][1]["content"] = [
        {"type": "text", "text": "What number is written in this image? Answer with the number only."},
        {"type": "image_url", "image_url": {"url": url}},
    ]
    payload = json.dumps(body).encode()
    reply = with_retry(lambda: http("POST", c["KILO_CHAT_URL"], payload,
                                    {"Content-Type": "application/json; charset=utf-8"}), delay)
    if reply.status == 200:
        text = answer_text(reply)
        if text:
            return Result("vision", "OK", reply, f"{model} read {text[:40]!r}")
        return Result("vision", "FAIL", reply, f"{model}: empty answer")
    if paid_model_refusal(reply):
        return Result("vision", "FAIL", reply, f"{model} asks for an account (PAID_MODEL_AUTH_REQUIRED)")
    return classify("vision", reply)


def check_image(c, delay):
    seed = int(time.time()) % 100000
    url = (c["POLLINATIONS_IMAGE_URL"] + urllib.parse.quote("a small red apple on a white table", safe="")
           + f"?width=256&height=256&seed={seed}")
    reply = with_retry(lambda: http("GET", url, timeout=120), delay)
    if reply.status == 200:
        if reply.content_type() == "image/jpeg" and reply.body[:3] == b"\xff\xd8\xff":
            return Result("image", "OK", reply, f"{len(reply.body)} bytes of JPEG")
        return Result("image", "FAIL", reply, f"content type {reply.content_type() or 'missing'}")
    return classify("image", reply, limited=(402, 429))


def check_dictation(c, delay):
    boundary = uuid.uuid4().hex
    parts = []
    for name, value in (("model", c["OVH_STT_MODEL"]), ("response_format", "json")):
        parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"\r\n\r\n{value}\r\n'.encode())
    parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="audio.wav"\r\n'
                 f'Content-Type: audio/wav\r\n\r\n'.encode() + silent_wav() + b"\r\n")
    parts.append(f"--{boundary}--\r\n".encode())
    body = b"".join(parts)
    headers = {"Content-Type": f"multipart/form-data; boundary={boundary}"}

    def post(url):
        return with_retry(lambda: http("POST", url, body, headers), delay)
    reply = post(c["OVH_STT_URL"])
    # As stt.cpp: the router host only if the model's own host is gone.
    if reply.status == 404 or reply.error.startswith("DNS"):
        reply = post(c["OVH_STT_FALLBACK_URL"])
    if reply.status == 200:
        try:
            ok = "text" in json.loads(reply.body)
        except ValueError:
            ok = False
        if ok:
            return Result("dictation", "OK", reply, "transcribed")
        return Result("dictation", "FAIL", reply, "no \"text\" in the answer")
    return classify("dictation", reply)


def run_checks(delay):
    c = read_constants()
    found = {}
    checks = [
        ("chat", lambda: check_chat(c, delay)),
        ("catalog", lambda: check_catalog(c, delay, found)),
        ("vision", lambda: check_vision(c, delay, found)),
        ("image", lambda: check_image(c, delay)),
        ("dictation", lambda: check_dictation(c, delay)),
    ]
    results = []
    for name, fn in checks:
        print(f"  {name} ...", flush=True)
        r = fn()
        print(f"    {r.state:8} {r.note}" + (f"  [HTTP {r.status}]" if r.status else ""), flush=True)
        if r.state == "FAIL" and r.excerpt:
            print(f"             {r.excerpt[:200]!r}", flush=True)
        results.append(r)
    return results


# ---- GitHub issue ----------------------------------------------------------------

def gh(args, dry_run, stdin=None):
    if dry_run and args[:1] == ["api"] and any(a in ("-X", "-f", "-F", "--input") for a in args):
        print("  [dry-run] gh " + " ".join(args))
        return ""
    out = subprocess.run(["gh"] + args, input=stdin, capture_output=True, text=True)
    if out.returncode != 0:
        raise RuntimeError(f"gh {' '.join(args)}: {out.stderr.strip()}")
    return out.stdout


def update_issue(report, repo, dry_run):
    failing = sorted(r["check"] for r in report["results"] if r["state"] == "FAIL")
    issues = json.loads(gh(["api", f"repos/{repo}/issues?labels={LABEL}&state=open&per_page=100"], dry_run) or "[]")
    issues = [i for i in issues if "pull_request" not in i]
    issue = issues[0] if issues else None

    if not failing:
        if issue:
            gh(["api", f"repos/{repo}/issues/{issue['number']}/comments", "-f",
                f"body=All checks pass again ({report['time']})."], dry_run)
            gh(["api", "-X", "PATCH", f"repos/{repo}/issues/{issue['number']}", "-f", "state=closed"], dry_run)
            print(f"  closed #{issue['number']}")
        else:
            print("  all OK, no open issue")
        return

    lines = [f"Checked at {report['time']} by the service monitor.", ""]
    for r in report["results"]:
        if r["state"] != "FAIL":
            continue
        lines += [f"### {r['check']}", f"- HTTP status: {r['http'] or 'none'}", f"- {r['note']}",
                  "", "```", (r["response"] or "(empty)")[:300], "```", ""]
    others = [f"{r['check']}: {r['state']}" for r in report["results"] if r["state"] != "FAIL"]
    if others:
        lines += ["Other checks: " + ", ".join(others) + ".", ""]
    lines.append(MARK.format(",".join(failing)))
    body = "\n".join(lines)

    if not issue:
        try:   # the label, once
            gh(["api", f"repos/{repo}/labels", "-f", f"name={LABEL}", "-f", "color=d73a4a",
                "-f", "description=A free service ChatNX uses is failing"], dry_run)
        except RuntimeError as e:
            if "already_exists" not in str(e) and "422" not in str(e):
                raise
        title = "Service check failed: " + ", ".join(failing)
        payload = json.dumps({"title": title, "body": body, "labels": [LABEL]})
        gh(["api", f"repos/{repo}/issues", "--input", "-"], dry_run, stdin=payload)
        print(f"  opened: {title}")
        return

    # An issue is open: comment only when the set of failing checks changed.
    texts = [issue.get("body") or ""]
    comments = json.loads(gh(["api", f"repos/{repo}/issues/{issue['number']}/comments?per_page=100"], dry_run) or "[]")
    texts += [c.get("body") or "" for c in comments]
    last = None
    for t in texts:
        for m in re.finditer(r"<!-- service-check failing: ([^ ]*) -->", t):
            last = m.group(1)
    if last == ",".join(failing):
        print(f"  #{issue['number']} already reports {', '.join(failing)}: nothing to add")
        return
    gh(["api", f"repos/{repo}/issues/{issue['number']}/comments", "--input", "-"], dry_run,
       stdin=json.dumps({"body": "The failing checks changed.\n\n" + body}))
    print(f"  commented on #{issue['number']}")


# ---- Main ------------------------------------------------------------------------

def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--report", help="write the results as JSON to this file")
    p.add_argument("--retry-delay", type=int, default=60, help="seconds before retrying a 5xx/timeout")
    p.add_argument("--update-issue", metavar="REPORT", help="open/comment/close the GitHub issue from a report")
    p.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", ""), help="owner/name (default: $GITHUB_REPOSITORY)")
    p.add_argument("--dry-run", action="store_true", help="with --update-issue: print the writes instead")
    a = p.parse_args()

    if a.update_issue:
        if not a.repo:
            sys.exit("--update-issue needs --repo or $GITHUB_REPOSITORY")
        update_issue(json.load(open(a.update_issue, encoding="utf-8")), a.repo, a.dry_run)
        return 0

    stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
    print(f"ChatNX service check, {stamp}")
    results = run_checks(a.retry_delay)
    report = {"time": stamp, "results": [r.as_dict() for r in results]}
    if a.report:
        with open(a.report, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
    failed = [r.name for r in results if r.state == "FAIL"]
    limited = [r.name for r in results if r.state == "LIMITED"]
    print(f"\n{len(results) - len(failed) - len(limited)} OK, {len(limited)} limited, {len(failed)} failed"
          + (f": {', '.join(failed)}" if failed else ""))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
