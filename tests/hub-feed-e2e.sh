#!/usr/bin/env bash
# Asima Hub's release feed: a feed is used only when the feed key signed it. A throwaway Ed25519 key
# (OpenSSL) signs a sample feed; Asima Hub must read it (stable versions, test versions only when
# asked, each file's https mirrors, Asima OS when the running edition is unknown, Cosmic when it
# is asked for, an ISO from elsewhere found by its SHA-256), and
# refuse it when a byte changed, the signature is missing, another key signed it or it is in the old
# format. No network: --check-feed reads files.
set -uo pipefail
HUB=${1:-build/asimaos-hub}
T=$(mktemp -d)
fails=0
check() { if eval "$2"; then echo "  ok    $1"; else echo "  FAIL  $1"; fails=$((fails + 1)); fi; }
export QT_QPA_PLATFORM=offscreen
hub() { "$HUB" --check-feed "$@" 2>/dev/null; }
keygen() { openssl genpkey -algorithm ed25519 -out "$1.pem" 2>/dev/null; }
pubhex() { openssl pkey -in "$1.pem" -pubout -outform DER | tail -c 32 | od -An -v -tx1 | tr -d ' \n'; }
sign() { openssl pkeyutl -sign -rawin -inkey "$T/test.pem" -in "$1" -out "$1.sig"; }

keygen "$T/test" && keygen "$T/other"
KEY=$(pubhex "$T/test")
OTHER=$(pubhex "$T/other")
SUM=$(printf 'a%.0s' {1..64})
ISO_SUM=$(printf 'b%.0s' {1..64})

cat > "$T/feed.json" <<EOF
{ "format": 2,
  "releases": [
    { "version": "2026.12.01.1", "productId": "asimaos", "channel": "beta", "date": "2026-12-01", "name": "Beta 1.13", "notes": ["One"],
      "update": { "url": "https://example.invalid/u.aosupd", "size": 10, "sha256": "$SUM" },
      "iso": { "url": "https://example.invalid/a.iso", "size": 20, "sha256": "$SUM" } },
    { "version": "2026.11.30.1", "productId": "asimaos", "channel": "stable", "date": "2026-11-30", "name": "Stable 1.12", "notes": ["Stable"],
      "update": { "url": "https://example.invalid/s.aosupd", "size": 10, "sha256": "$SUM",
                  "mirrors": ["https://mirror.invalid/s.aosupd", "http://plain.invalid/s.aosupd"] },
      "iso": { "url": "https://example.invalid/s.iso", "size": 20, "sha256": "$SUM" } },
    { "version": "2026.11.18.1", "productId": "asimaos-lts", "channel": "beta", "date": "2026-11-18", "name": "Beta 1.12", "notes": ["Two"],
      "iso": { "url": "https://example.invalid/lts.iso", "size": 30, "sha256": "$ISO_SUM" } },
    { "version": "not-a-version", "notes": ["ignored"] } ],
  "news": [ { "date": "2026-12-01", "title": "Out now", "text": "News.", "link": "https://example.invalid/n" },
            { "date": "no date", "title": "ignored" } ],
  "groups": [ { "id": "gaming", "title": "Gaming", "apps": [ { "kind": "flatpak", "id": "com.valvesoftware.Steam", "name": "Steam" } ] } ],
  "look": { "id": "test-look", "title": "Test look", "files": [ { "name": "t.tar.gz", "url": "https://example.invalid/t.tar.gz", "sha256": "$SUM" } ],
            "parts": [ { "kind": "global-theme", "id": "org.example.test", "file": "t.tar.gz", "path": "look", "name": "Test" } ] },
  "hub": { "version": "2027.01.09", "channel": "stable",
           "linux": { "url": "https://example.invalid/AsimaHub-x86_64.AppImage", "size": 40, "sha256": "$SUM" },
           "windows": { "url": "https://example.invalid/AsimaHub-Setup-x86_64.exe", "size": 50, "sha256": "$SUM" } },
  "reports": { "email": "reports@example.invalid" } }
EOF
sign "$T/feed.json"

R=$(hub "$T/feed.json" --feed-key "$KEY")
check "a feed signed with the feed key is read"                 '[[ $R == *"\"ok\":true"* ]]'
check "…and carries Asima Hub's own newer version"             '[[ $R == *"\"hub\":\"2027.01.09\""* && $R == *"\"hubNewer\":true"* ]]'
check "…the newest stable release, its name, update file and ISO" '[[ $R == *"\"latest\":\"2026.11.30.1\""* && $R == *"\"name\":\"Stable 1.12\""* && $R == *"\"productId\":\"asimaos\""* && $R == *s.aosupd* && $R == *s.iso* && $R == *"\"test\":false"* ]]'
check "…the update's https mirrors only"                        '[[ $R == *"\"mirrors\":\"https://mirror.invalid/s.aosupd\""* ]]'
check "…only the valid stable releases and news"                '[[ $R == *"\"releases\":1"* && $R == *"\"news\":1"* ]]'
R=$(hub "$T/feed.json" --feed-key "$KEY" --test-versions)
check "with test versions: the newest Main release of any channel" '[[ $R == *"\"latest\":\"2026.12.01.1\""* && $R == *"\"name\":\"Beta 1.13\""* && $R == *u.aosupd* && $R == *a.iso* && $R == *"\"test\":true"* && $R == *"\"releases\":2"* ]]'
check "…a signed LTS release is not offered to Main"             '[[ $R != *"\"latest\":\"2026.11.18.1\""* ]]'
R=$(hub "$T/feed.json" --feed-key "$KEY" --edition asimaos-lts)
check "the Cosmic edition: no stable release, so none"   '[[ $R == *"\"ok\":true"* && $R == *"\"edition\":\"asimaos-lts\""* && $R == *"\"latest\":\"\""* && $R == *"\"releases\":0"* ]]'
R=$(hub "$T/feed.json" --feed-key "$KEY" --edition asimaos-lts --test-versions)
check "…with test versions: the LTS release, and only it"       '[[ $R == *"\"latest\":\"2026.11.18.1\""* && $R == *"\"name\":\"Beta 1.12\""* && $R == *"\"productId\":\"asimaos-lts\""* && $R == *"\"releases\":1"* ]]'
check "…both editions' newest versions are known"               '[[ $R == *"\"newest-asimaos\":\"2026.12.01.1\""* && $R == *"\"newest-asimaos-lts\":\"2026.11.18.1\""* ]]'
R=$(hub "$T/feed.json" --feed-key "$KEY" --edition something-else)
check "an unknown edition keeps Asima OS"                       '[[ $R == *"\"edition\":\"asimaos\""* && $R == *"\"latest\":\"2026.11.30.1\""* ]]'
R=$(hub "$T/feed.json" --feed-key "$KEY" --iso-sha256 "$ISO_SUM")
check "an ISO from elsewhere matches its named release by SHA-256" '[[ $R == *"\"isoMatch\":\"Asima OS Cosmic Beta 1.12\""* ]]'
python3 - "$T/feed.json" "$T/feed-old-name.json" <<'PY'
import json
import sys
source, target = sys.argv[1:]
with open(source, encoding="utf-8") as f:
    feed = json.load(f)
for release in feed["releases"]:
    if release.get("productId") == "asimaos-lts":
        release.pop("name", None)
with open(target, "w", encoding="utf-8") as f:
    json.dump(feed, f)
PY
sign "$T/feed-old-name.json"
R=$(hub "$T/feed-old-name.json" --feed-key "$KEY" --iso-sha256 "$ISO_SUM")
check "an older feed without a release name keeps the edition and version" '[[ $R == *"\"isoMatch\":\"Asima OS Cosmic 2026.11.18.1\""* ]]'
R=$(hub "$T/feed.json" --feed-key "$KEY" --iso-sha256 "$(printf 'c%.0s' {1..64})")
check "…an ISO the feed doesn't list matches nothing"           '[[ $R == *"\"isoMatch\":\"\""* ]]'

sed 's/Out now/Out NOW/' "$T/feed.json" > "$T/changed.json" && cp "$T/feed.json.sig" "$T/changed.json.sig"
R=$(hub "$T/changed.json" --feed-key "$KEY")
check "a feed changed after signing is refused"                 '[[ $? -ne 0 && $R == *"\"ok\":false"* && $R == *signed* ]]'
R=$(hub "$T/feed.json" --feed-key "$OTHER")
check "a feed signed with another key is refused"               '[[ $? -ne 0 && $R == *"\"ok\":false"* ]]'
R=$(hub "$T/feed.json")
check "the built-in key refuses a feed signed with a test key"  '[[ $? -ne 0 && $R == *"\"ok\":false"* ]]'
cp "$T/feed.json" "$T/unsigned.json"
R=$(hub "$T/unsigned.json" --feed-key "$KEY")
check "a feed without its signature is refused"                 '[[ $? -ne 0 && $R == *"\"ok\":false"* ]]'

sed 's#https://example.invalid/u.aosupd#http://example.invalid/u.aosupd#' "$T/feed.json" > "$T/http.json" && sign "$T/http.json"
R=$(hub "$T/http.json" --feed-key "$KEY" --test-versions)
check "an update file without https is not offered"             '[[ $R == *"\"ok\":true"* && $R == *"\"update\":\"\""* ]]'
printf '{ "format": 1, "releases": [] }\n' > "$T/old.json" && sign "$T/old.json"
R=$(hub "$T/old.json" --feed-key "$KEY")
check "the old format is refused, even when signed"             '[[ $? -ne 0 && $R == *"understand"* ]]'

rm -rf "$T"
if [[ $fails -eq 0 ]]; then echo "Asima Hub feed: all checks passed"; else echo "Asima Hub feed: $fails check(s) failed"; exit 1; fi
