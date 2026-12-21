#!/usr/bin/env python3
"""Build and sign the update manifest.

The plugin verifies the payload against the ed25519 public key compiled into it
(src/update/Updater.h). The private key lives in the FRTS_SIGNING_KEY secret of
the source repository and never appears in a file or a log; this script only
reports the public key it derived, so a wrong or stale secret fails loudly here
instead of shipping a manifest that every installed copy would reject.
"""

import argparse
import base64
import hashlib
import json
import os
import sys

EXPECTED_PUBLIC_HEX = "559e434c14dd4f443f669021e54cfaeb1b9bda7da93d2f9b4a83f3002a0042f9"


def load_private_key(raw: str) -> bytes:
    """Accepts the secret as hex, base64 or the raw 32 bytes."""
    text = raw.strip()
    if not text:
        raise SystemExit("FRTS_SIGNING_KEY is empty")

    if len(text) == 64:
        try:
            return bytes.fromhex(text)
        except ValueError:
            pass

    try:
        decoded = base64.b64decode(text, validate=True)
        if len(decoded) == 32:
            return decoded
    except Exception:
        pass

    if len(text) == 32:
        return text.encode("latin-1")

    raise SystemExit(f"cannot read a 32 byte key out of FRTS_SIGNING_KEY (length {len(text)})")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", required=True)
    ap.add_argument("--setup", required=True, help="the setup .exe that was built")
    ap.add_argument("--out", default="update.json")
    ap.add_argument("--base-url", required=True,
                    help="release download base, without a trailing slash")
    args = ap.parse_args()

    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    from cryptography.hazmat.primitives import serialization

    private = Ed25519PrivateKey.from_private_bytes(load_private_key(os.environ.get("FRTS_SIGNING_KEY", "")))
    public = private.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()

    if public != EXPECTED_PUBLIC_HEX:
        print(f"signing key does not match the key in the plugin: derived {public}", file=sys.stderr)
        return 2

    with open(args.setup, "rb") as fh:
        blob = fh.read()

    payload = {
        "version": args.version,
        "setup_url": f"{args.base_url}/Bimbo-Stem-Setup-{args.version}.exe",
        "setup_sha256": hashlib.sha256(blob).hexdigest(),
        "setup_size": len(blob),
        # The setup carries the model. These stay empty until a model-only update
        # is published; the plugin downloads one only when a hash is present.
        "model_url": "https://huggingface.co/HRSadeghi/demucs-onnx/resolve/main/htdemucs_int8.onnx",
        "model_sha256": "",
        "model_size": 0,
        "notes": f"Bimbo Stem {args.version}",
    }

    raw = json.dumps(payload, separators=(",", ":"), sort_keys=True).encode()
    sig = private.sign(raw)

    doc = {"payload": base64.b64encode(raw).decode(), "sig": sig.hex()}
    with open(args.out, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, indent=2)
        fh.write("\n")

    print(f"signed {args.version}: {len(blob)} bytes, sha256 {payload['setup_sha256']}")
    print(f"public key {public}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
