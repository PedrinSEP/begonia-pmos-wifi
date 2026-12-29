#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build a minimal zero-permission, zero-code, zero-icon stub APK
for package app.revanced.android.gms using only stdlib + openssl."""
import base64
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import zipfile

PKG = "app.revanced.android.gms"
VERSION_CODE = 250932004
VERSION_NAME = "0.3.13.2.250932"
MIN_SDK = 21
TARGET_SDK = 29

RES_STRING_POOL_TYPE = 0x0001
RES_XML_TYPE = 0x0003
RES_XML_RESOURCE_MAP_TYPE = 0x0180
RES_XML_START_NAMESPACE_TYPE = 0x0100
RES_XML_END_NAMESPACE_TYPE = 0x0101
RES_XML_START_ELEMENT_TYPE = 0x0102
RES_XML_END_ELEMENT_TYPE = 0x0103

TYPE_STRING = 0x03
TYPE_INT_DEC = 0x10

ATTR_IDS = {
    "versionCode": 0x0101021B,
    "versionName": 0x0101021C,
    "minSdkVersion": 0x0101020C,
    "targetSdkVersion": 0x01010270,
    "label": 0x01010001,
    "hasCode": 0x0101000C,
}

ANDROID_NS = "http://schemas.android.com/apk/res/android"


def chunk(ctype, header_extra, body):
    header_size = 8 + len(header_extra)
    total = header_size + len(body)
    return struct.pack("<HHI", ctype, header_size, total) + header_extra + body


def build_axml():
    attr_names = [
        "versionCode",
        "versionName",
        "minSdkVersion",
        "targetSdkVersion",
        "label",
        "hasCode",
    ]
    strings = attr_names + [
        "android",
        ANDROID_NS,
        "manifest",
        "package",
        PKG,
        VERSION_NAME,
        "uses-sdk",
        "application",
        "ReVanced Stub",
    ]
    sidx = {s: i for i, s in enumerate(strings)}

    pool_data = bytearray()
    offsets = []
    for s in strings:
        offsets.append(len(pool_data))
        pool_data += struct.pack("<H", len(s)) + s.encode("utf-16le") + b"\x00\x00"
    while len(pool_data) % 4 != 0:
        pool_data += b"\x00"

    strings_start = 28 + 4 * len(strings)
    sp_header_extra = struct.pack("<IIIII", len(strings), 0, 0, strings_start, 0)
    sp_body = b"".join(struct.pack("<I", o) for o in offsets) + bytes(pool_data)
    sp_chunk = chunk(RES_STRING_POOL_TYPE, sp_header_extra, sp_body)
    rm_chunk = chunk(RES_XML_RESOURCE_MAP_TYPE, b"", b"".join(struct.pack("<I", ATTR_IDS[n]) for n in attr_names))

    def ns_start(prefix, uri):
        return chunk(RES_XML_START_NAMESPACE_TYPE, struct.pack("<II", 1, 0xFFFFFFFF), struct.pack("<II", sidx[prefix], sidx[uri]))

    def ns_end(prefix, uri):
        return chunk(RES_XML_END_NAMESPACE_TYPE, struct.pack("<II", 1, 0xFFFFFFFF), struct.pack("<II", sidx[prefix], sidx[uri]))

    def attr_str(ns, name, val_str):
        return struct.pack("<IIIHBBI", sidx[ns] if ns else 0xFFFFFFFF, sidx[name], sidx[val_str], 8, 0, TYPE_STRING, sidx[val_str])

    def attr_int(ns, name, val_int):
        return struct.pack("<IIIHBBI", sidx[ns] if ns else 0xFFFFFFFF, sidx[name], 0xFFFFFFFF, 8, 0, TYPE_INT_DEC, val_int & 0xFFFFFFFF)

    def attr_bool(ns, name, val_bool):
        return struct.pack("<IIIHBBI", sidx[ns] if ns else 0xFFFFFFFF, sidx[name], 0xFFFFFFFF, 8, 0, 0x12, 0xFFFFFFFF if val_bool else 0)

    def elem_start(name, attrs, line=1):
        body = struct.pack("<IIHHHHHH", 0xFFFFFFFF, sidx[name], 20, 20, len(attrs), 0, 0, 0) + b"".join(attrs)
        return chunk(RES_XML_START_ELEMENT_TYPE, struct.pack("<II", line, 0xFFFFFFFF), body)

    def elem_end(name, line=1):
        return chunk(RES_XML_END_ELEMENT_TYPE, struct.pack("<II", line, 0xFFFFFFFF), struct.pack("<II", 0xFFFFFFFF, sidx[name]))

    xml_body = (
        sp_chunk
        + rm_chunk
        + ns_start("android", ANDROID_NS)
        + elem_start("manifest", [attr_int(ANDROID_NS, "versionCode", VERSION_CODE), attr_str(ANDROID_NS, "versionName", VERSION_NAME), attr_str(None, "package", PKG)], 2)
        + elem_start("uses-sdk", [attr_int(ANDROID_NS, "minSdkVersion", MIN_SDK), attr_int(ANDROID_NS, "targetSdkVersion", TARGET_SDK)], 3)
        + elem_end("uses-sdk", 3)
        + elem_start("application", [attr_str(ANDROID_NS, "label", "ReVanced Stub"), attr_bool(ANDROID_NS, "hasCode", False)], 4)
        + elem_end("application", 4)
        + elem_end("manifest", 5)
        + ns_end("android", ANDROID_NS)
    )
    return chunk(RES_XML_TYPE, b"", xml_body)


def sha256_b64(data: bytes) -> str:
    return base64.b64encode(hashlib.sha256(data).digest()).decode("ascii")


def build_apk(out_path: str):
    axml = build_axml()
    manifest_mf = (
        "Manifest-Version: 1.0\r\nCreated-By: stub-builder\r\n\r\n"
        f"Name: AndroidManifest.xml\r\nSHA-256-Digest: {sha256_b64(axml)}\r\n\r\n"
    ).encode("utf-8")
    entry_block = f"Name: AndroidManifest.xml\r\nSHA-256-Digest: {sha256_b64(axml)}\r\n\r\n".encode("utf-8")
    cert_sf = (
        "Signature-Version: 1.0\r\nCreated-By: stub-builder\r\n"
        f"SHA-256-Digest-Manifest: {sha256_b64(manifest_mf)}\r\n\r\n"
        f"Name: AndroidManifest.xml\r\nSHA-256-Digest: {sha256_b64(entry_block)}\r\n\r\n"
    ).encode("utf-8")

    with tempfile.TemporaryDirectory() as td:
        key_p, cert_p, sf_p, rsa_p = [os.path.join(td, n) for n in ("k.pem", "c.pem", "CERT.SF", "CERT.RSA")]
        subprocess.check_call(
            ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key_p, "-out", cert_p, "-days", "3650", "-subj", "/CN=ReVanced Stub/O=Local/C=BR"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        with open(sf_p, "wb") as f:
            f.write(cert_sf)
        subprocess.check_call(["openssl", "cms", "-sign", "-binary", "-noattr", "-in", sf_p, "-signer", cert_p, "-inkey", key_p, "-outform", "DER", "-out", rsa_p, "-md", "sha256"])
        with open(rsa_p, "rb") as f:
            cert_rsa = f.read()

    with zipfile.ZipFile(out_path, "w", compression=zipfile.ZIP_STORED) as z:
        z.writestr("AndroidManifest.xml", axml)
        z.writestr("META-INF/MANIFEST.MF", manifest_mf)
        z.writestr("META-INF/CERT.SF", cert_sf)
        z.writestr("META-INF/CERT.RSA", cert_rsa)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "revanced-gms-stub.apk"
    build_apk(out)
    print(f"Built {out} ({os.path.getsize(out)} bytes)")
