#!/usr/bin/env python3
"""Check the live update feed the way an installed plugin checks it.

This is the feed the plugin actually reads, not a fixture. It fetches the
manifest, verifies its signature against the public key compiled into the plugin,
resolves the installer URL the manifest names, downloads it, and checks its size
and SHA-256. Anything that would leave an installed copy unable to update - a
wrong repository in the URL, a 404, a hash that does not match - fails here.

With --emit it also writes a signed manifest for a chosen version that keeps the
live installer URL and hash, so the update round trip can exercise the real
download without publishing a fake release.
"""

import argparse
import base64
import hashlib
import json
import os
import sys
import urllib.request

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey

from sign_manifest import EXPECTED_PUBLIC_HEX, load_private_key

FEED = "https://github.com/MoZian9/frts-stem/releases/latest/download/update.json"


def fetch(url, limit=None):
    req = urllib.request.Request(url, headers={"User-Agent": "frts-update-check"})
    with urllib.request.urlopen(req, timeout=120) as response:
        data = response.read() if limit is None else response.read(limit)
        return data, response.status, response.geturl()


def verify(doc):
    payload = base64.b64decode(doc["payload"])
    signature = bytes.fromhex(doc["sig"])
    Ed25519PublicKey.from_public_bytes(bytes.fromhex(EXPECTED_PUBLIC_HEX)).verify(signature, payload)
    return json.loads(payload)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--feed", default=FEED)
    ap.add_argument("--download", action="store_true", help="fetch the installer and check its hash")
    ap.add_argument("--emit", help="write a signed manifest for --version that keeps the live installer")
    ap.add_argument("--version", help="version to advertise in the emitted manifest")
    ap.add_argument("--expect-version", help="fail unless the feed advertises this version")
    args = ap.parse_args()

    raw, status, final = fetch(args.feed)
    print(f"feed {args.feed} -> {status}, {len(raw)} bytes from {final}")

    doc = json.loads(raw)
    try:
        payload = verify(doc)
    except InvalidSignature:
        print("the live manifest is not signed by the plugin's key", file=sys.stderr)
        return 2

    print(f"signature ok, version {payload.get('version')}")

    if args.expect_version and payload.get("version") != args.expect_version:
        print(f"the feed advertises {payload.get('version')}, expected {args.expect_version}", file=sys.stderr)
        return 9
    url = payload.get("setup_url", "")
    print(f"installer {url}")

    if "frts-stem-releases" in url:
        print("the manifest points at the old releases repository", file=sys.stderr)
        return 3

    if args.download:
        blob, code, _ = fetch(url)
        if code != 200:
            print(f"the installer URL answered {code}", file=sys.stderr)
            return 4
        if len(blob) != payload.get("setup_size"):
            print(f"size mismatch: manifest {payload.get('setup_size')}, got {len(blob)}", file=sys.stderr)
            return 5
        digest = hashlib.sha256(blob).hexdigest()
        if digest != payload.get("setup_sha256"):
            print(f"hash mismatch: manifest {payload.get('setup_sha256')}, got {digest}", file=sys.stderr)
            return 6
        print(f"installer downloads and matches: {len(blob)} bytes, sha256 {digest}")

    if args.emit:
        if not args.version:
            print("--emit needs --version", file=sys.stderr)
            return 7

        private = Ed25519PrivateKey.from_private_bytes(load_private_key(os.environ.get("FRTS_SIGNING_KEY", "")))
        public = private.public_key().public_bytes(
            serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()
        if public != EXPECTED_PUBLIC_HEX:
            print("the signing key does not match the plugin's key", file=sys.stderr)
            return 8

        payload["version"] = args.version
        payload["notes"] = f"Bimbo Stem {args.version} (round trip)"
        body = json.dumps(payload, separators=(",", ":"), sort_keys=True).encode()
        emitted = {"payload": base64.b64encode(body).decode(), "sig": private.sign(body).hex()}
        with open(args.emit, "w", encoding="utf-8") as fh:
            json.dump(emitted, fh, indent=2)
            fh.write("\n")
        print(f"wrote {args.emit} for {args.version}, installer {payload['setup_url']}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
