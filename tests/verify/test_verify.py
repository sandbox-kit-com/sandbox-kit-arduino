"""SHA-256 and the checking of Ed25519 signatures that boards without a library of their own use."""
import base64
import hashlib

# Signatures of a SHA-256 made with OpenSSL, each with a key of its own (the private keys were thrown away).
SIGNED = [
    ("d3N1rA3K5BVXClZqZXV3nxh5DFV/H892JmKCkASQglmaaUMk32ufG5W6Or8NwdC2XvO5NibzPt2TsMrYUQIQBA==", "5dcb6b94ad2653f1de0f434d8b661bbf0d1a53371d40ea8b6f1fffbab8cc5746", "E2zgddyW4B9RgHCPtzYCc1oV1wwur6c4IzJS2Z5KxQs="),
    ("R4lYwGOYt490XfoBn122rb8aMUqeKrhRi9o6sPzoGDoemD71/HnW4jBfuqtDd25azjdSNJzpKtBTkJmJ4OaVDA==", "71c7c4e3a5a132813a3acb1dbb1516dfbeeae2d2a9ba75a5f3cf64182ed51960", "MV2jErUIkZwwHdsJb2Lg2ahWpV3fyqj6JTGRCOusMm8="),
    ("t09Zuag0Sqni8pAplKrnbVfBrRefyKjdoZEX+eRCxqWJn5+KurbtBMEH190lVuangWa9fDn5qiIA2aYR/PXXAA==", "1f2a6e0c071f23cc4146ee32ded6c6d1128661f5f29e2ee6eb82e50ee57e0559", "PKApxrDQQ2TlJWvrSxAvAPU5Z/yB2nYVMgyjvPUtoB8="),
    ("8XjG0nsjBwgMGRcr2kOhq1KxQB2/hZXmv1XtnKaRQOKFcHwvpJr3I1kM+7/dwC5RmpzcQE6d5Ne8TvjisYHJCg==", "8cdd319346c8c117a69ac8500eb3ca7e02e6ad2d0b48085fcf9c02ce7c32979c", "vJwBlXS+bEAp3OoZVoPnWa1EK21bthZMLN3y3AAw3TA="),
    ("gZ/rqpLul9Y9p0rQY0l4kAog5QM9szaL6v5dMOzD5d1WXbQVuvUulPqfcQ5qwjCdwRAVrmtBS/PODdC7o+iqDg==", "8c20403c4d9fe7f299d7dc28c0dd78e8c400463c34a4d9c50ea468b95f05cf61", "2vzmRI43WHsmWaZQFQ3IPZSY1CS/qRec2JgJSVVfduo="),
    ("CWdxtJJKaSo+yk+lqrQsJ6XTRiy03L+RsA7MhsbwUsUHKHIpOT0zkLhxidzc+PzUHFPxmTWdTJhfeUBDaLITCA==", "a29c97ebaf4d0cc01008ba9ee808c1c28ff00f9642ac6ed15db11db221f2d073", "dPz4kzfbwXiBlFcJVxjacZSu/HWaQg9O/AP6VIxP+Fs="),
    ("zAGDcKzhhYwyYsU6wXcia5k+aSIHdmJRg52zTsAPcgL1tT35pDx59eLJqnOBkUm75ASJAq8ROVDGPduDDqonAA==", "b668014d8f16a9e19af927dc0e2bfca65d35fbf1e9b7c82840fc990c0b341fcd", "LRqa2wp781raoVBTI6naSwsKSEK9b7rBBkPj7gy1X3s="),
    ("Gm52DBmjTq2HrkJDnvN7IemOLjKf7ynR4RJnZ+chms14+6BGF/nSOvJBNw76SjekwDcIrPxIVT89sacQ/HtLCA==", "14e695f0ca1f8fa84ea166462b6a8247a8324358e6930886ff336ce7b4ff9e6f", "fFEMTj5VasX+/BKHq0bSV9SUSIubkIf5KAEIBWlSgg0="),
]
L = 2**252 + 27742317777372353535851937790883648493


def test_verify(dut):
    dut.expect_exact("READY", timeout=20)

    def genuine(signature, sha256, key):
        dut.write(f"{signature} {sha256} {key}\n")
        return dut.expect(r"VERIFY (\d)", timeout=20).group(1) == b"1"

    def flipped(text, bit):
        raw = bytearray(base64.b64decode(text))
        raw[bit // 8] ^= 1 << bit % 8
        return base64.b64encode(raw).decode()

    for signature, sha256, key in SIGNED:
        assert genuine(signature, sha256, key)
        assert genuine(signature, sha256.upper(), key)
    signature, sha256, key = SIGNED[0]
    for bit in (0, 7, 100, 255, 256, 300, 500, 511):
        assert not genuine(flipped(signature, bit), sha256, key), bit
    for bit in (0, 1, 130, 254, 255):
        assert not genuine(signature, sha256, flipped(key, bit)), bit
    assert not genuine(signature, SIGNED[1][1], key)
    assert not genuine(signature, sha256, SIGNED[1][2])
    # The same signature written another way (S + L), and what is not a signature at all.
    raw = base64.b64decode(signature)
    other = raw[:32] + (int.from_bytes(raw[32:], "little") + L).to_bytes(32, "little")
    assert not genuine(base64.b64encode(other).decode(), sha256, key)
    for bad in ("x", signature[:-8], signature + "AAAA", signature.replace(signature[5], "*", 1)):
        assert not genuine(bad, sha256, key), bad
    assert not genuine(signature, sha256[:-2], key)
    assert not genuine(signature, sha256, "AAAA")

    for length in (0, 1, 55, 56, 63, 64, 65, 119, 120, 1000, 70000):
        dut.write(f"sha {length}\n")
        got = dut.expect(r"SHA ([0-9a-f]{64})", timeout=20).group(1).decode()
        assert got == hashlib.sha256(bytes(i * 7 & 255 for i in range(length))).hexdigest(), length
