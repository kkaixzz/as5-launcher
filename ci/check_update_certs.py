#!/usr/bin/env python3
"""Verify the CA certificates bundled in src/update_certs.h.

src/updater.cpp hands these to libSceHttp (sceHttpsLoadCert) only after the
console reports a TLS or certificate failure while downloading an update. One
wrong character would make the console reject a certificate, so CI extracts
every PEM block from the header and
  - parses it with openssl (subject, issuer, expiry and SHA-256 are printed),
  - checks the two roots against their published SHA-256 fingerprints,
  - verifies each certificate's signature with its bundled issuer,
  - compares it with the copy Let's Encrypt publishes (when reachable).
Every PEM line must end in CR LF, the form the console's TLS library reads.
"""
import os
import re
import subprocess
import sys
import tempfile
import urllib.request

BS = chr(92)  # backslash
CRLF_ESCAPE = BS + "r" + BS + "n"  # the C escape sequence written in the header

# name in the header -> (published copy, SHA-256 pin or None, issuer in the header)
EXPECTED = {
    "int-yr1": ("https://letsencrypt.org/certs/gen-y/int-yr1.pem", None, "root-yr"),
    "int-yr2": ("https://letsencrypt.org/certs/gen-y/int-yr2.pem", None, "root-yr"),
    "int-yr3": ("https://letsencrypt.org/certs/gen-y/int-yr3.pem", None, "root-yr"),
    "root-yr": ("https://letsencrypt.org/certs/gen-y/root-yr.pem",
                "E57B7E6F150C419102E8D5C055729FF967B9D1A829BF00CEC89CA604EBF4A86F", "root-yr"),
    "isrg-root-x1": ("https://letsencrypt.org/certs/isrgrootx1.pem",
                     "96BCEC06264976F37460779ACF28C5A7CFE8A3C0AAE11A8FFCEE05C0BDDF08C6", "isrg-root-x1"),
}

NAME_LINE = re.compile(r"^\s*//\s*cert:\s*(\S+)")
STRING_LINE = re.compile(r'^\s*"([^"]*)"')


def fail(message):
    print("::error::" + message)
    sys.exit(1)


def extract(path):
    certs, name, lines = {}, None, None
    with open(path, encoding="ascii") as f:
        for raw in f:
            m = NAME_LINE.match(raw)
            if m:
                name, lines = m.group(1), []
                continue
            m = STRING_LINE.match(raw)
            if not m or lines is None:
                continue
            text = m.group(1)
            if not text.endswith(CRLF_ESCAPE):
                fail(f"{name}: a PEM line does not end in CR LF: {text!r}")
            text = text[:-len(CRLF_ESCAPE)]
            lines.append(text)
            if text == "-----END CERTIFICATE-----":
                certs[name] = "\n".join(lines) + "\n"
                name, lines = None, None
    return certs


def base64_body(pem):
    return "".join(l.strip() for l in pem.splitlines() if l.strip() and not l.startswith("-----"))


def openssl(*args):
    r = subprocess.run(["openssl", *args], capture_output=True, text=True)
    return r.returncode, (r.stdout + r.stderr).strip()


def main():
    header = sys.argv[1] if len(sys.argv) > 1 else "src/update_certs.h"
    certs = extract(header)
    if sorted(certs) != sorted(EXPECTED):
        fail(f"{header} holds {sorted(certs)}, expected {sorted(EXPECTED)}")
    tmp = tempfile.mkdtemp()
    files = {}
    for name, pem in certs.items():
        files[name] = os.path.join(tmp, name + ".pem")
        with open(files[name], "w", encoding="ascii") as f:
            f.write(pem)
    for name in sorted(certs):
        url, pin, issuer = EXPECTED[name]
        rc, out = openssl("x509", "-in", files[name], "-noout", "-subject", "-issuer", "-enddate",
                          "-fingerprint", "-sha256")
        print(f"[{name}]")
        print(out)
        if rc != 0:
            fail(f"{name}: openssl cannot read the bundled certificate")
        m = re.search(r"Fingerprint=([0-9A-Fa-f:]+)", out)
        sha = m.group(1).replace(":", "").upper() if m else ""
        if pin and sha != pin:
            fail(f"{name}: SHA-256 {sha} is not the published {pin}")
        rc, out = openssl("verify", "-no-CApath", "-no-CAstore", "-CAfile", files[issuer], files[name])
        print(f"  signature checked with {issuer}: {out}")
        if rc != 0:
            fail(f"{name}: its signature does not verify with {issuer}")
        try:
            with urllib.request.urlopen(url, timeout=20) as resp:
                published = resp.read().decode("ascii")
        except Exception as e:  # network trouble only warns; the checks above still ran
            print(f"::warning::{name}: could not download {url} to compare ({e})")
            continue
        if base64_body(published) != base64_body(certs[name]):
            fail(f"{name}: differs from {url}")
        print(f"  identical to {url}")
    print(f"All {len(certs)} bundled update CA certificates verified.")


if __name__ == "__main__":
    main()
