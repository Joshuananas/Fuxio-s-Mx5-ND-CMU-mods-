import ctypes
import ipaddress
import re
import struct
import unittest


class WifiPayload(ctypes.LittleEndianStructure):
    _pack_ = 4
    _fields_ = [
        ("ip", ctypes.c_char * 128),
        ("port", ctypes.c_uint32),
        ("bssid", ctypes.c_char * 128),
        ("ssid", ctypes.c_char * 128),
        ("passphrase", ctypes.c_char * 256),
        ("security", ctypes.c_uint32),
        ("channel_count", ctypes.c_uint32),
        ("channels", ctypes.c_uint32 * 10),
        ("receive_window", ctypes.c_uint32),
    ]


def make_payload(ip, port, bssid, ssid, passphrase, security, channels, receive_window):
    ipaddress.IPv4Address(ip)
    if not 1 <= port <= 65535:
        raise ValueError("Invalid TCP port")
    if not re.fullmatch(r"(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}", bssid):
        raise ValueError("Invalid BSSID")
    if security not in range(1, 10):
        raise ValueError("Unsupported SDK security value")
    if not 1 <= len(channels) <= 10:
        raise ValueError("Invalid channel count")
    if any(not 0 < channel <= 0xFFFFFFFF for channel in channels):
        raise ValueError("Invalid channel word")
    if not 0x4000 <= receive_window <= 0xFFFFFFFF:
        raise ValueError("Invalid receive window")
    payload = WifiPayload()
    for name, value, capacity in (
        ("ip", ip, 128),
        ("bssid", bssid, 128),
        ("ssid", ssid, 128),
        ("passphrase", passphrase, 256),
    ):
        encoded = value.encode("utf-8")
        if b"\0" in encoded or len(encoded) >= capacity:
            raise ValueError("Text does not fit the ABI buffer")
        if name in ("bssid", "ssid") and not encoded:
            raise ValueError("Missing network identifier")
        setattr(payload, name, encoded)
    payload.port = port
    payload.security = security
    payload.channel_count = len(channels)
    payload.channels[:len(channels)] = channels
    payload.receive_window = receive_window
    return bytes(payload)


class WifiPayloadTests(unittest.TestCase):
    def arguments(self, **overrides):
        arguments = dict(
            ip="192.0.2.10",
            port=5277,
            bssid="02:00:00:00:00:01",
            ssid="OfflineFixture",
            passphrase="offline-fixture-only",
            security=1,
            channels=[0x01020304],
            receive_window=0x4000,
        )
        arguments.update(overrides)
        return arguments

    def test_abi_size_and_offsets(self):
        self.assertEqual(ctypes.sizeof(WifiPayload), 0x2B8)
        expected = dict(ip=0, port=0x80, bssid=0x84, ssid=0x104,
                        passphrase=0x184, security=0x284, channel_count=0x288,
                        channels=0x28C, receive_window=0x2B4)
        for name, offset in expected.items():
            with self.subTest(field=name):
                self.assertEqual(getattr(WifiPayload, name).offset, offset)

    def test_serialized_transport_fields(self):
        payload = make_payload(**self.arguments())
        self.assertEqual(len(payload), 696)
        self.assertEqual(payload[:11], b"192.0.2.10\0")
        self.assertEqual(struct.unpack_from("<I", payload, 0x80)[0], 5277)
        self.assertEqual(struct.unpack_from("<I", payload, 0x2B4)[0], 0x4000)

    def test_internal_transport_reconstruction(self):
        payload = make_payload(**self.arguments())
        transport = payload[:0x84] + payload[0x2B4:0x2B8]
        self.assertEqual(len(transport), 0x88)
        self.assertEqual(struct.unpack_from("<II", transport, 0x80), (5277, 0x4000))

    def test_channel_words_are_little_endian(self):
        payload = make_payload(**self.arguments())
        self.assertEqual(payload[0x28C:0x290], b"\x04\x03\x02\x01")
        self.assertEqual(payload[0x290:0x2B4], bytes(36))

    def test_channel_count_boundaries(self):
        for count in (1, 10):
            payload = make_payload(**self.arguments(channels=list(range(1, count + 1))))
            self.assertEqual(struct.unpack_from("<I", payload, 0x288)[0], count)
        for channels in ([], list(range(1, 12))):
            with self.assertRaises(ValueError):
                make_payload(**self.arguments(channels=channels))

    def test_sdk_security_range_without_protocol_assumptions(self):
        for security in range(1, 10):
            payload = make_payload(**self.arguments(security=security))
            self.assertEqual(struct.unpack_from("<I", payload, 0x284)[0], security)
        for security in (0, 10, -1, 32):
            with self.assertRaises(ValueError):
                make_payload(**self.arguments(security=security))

    def test_invalid_network_parameters(self):
        for override in (dict(ip="not-an-ip"), dict(port=0), dict(port=65536),
                         dict(bssid="invalid"), dict(ssid=""), dict(ssid="a\0b"),
                         dict(passphrase="a" * 256), dict(receive_window=16383)):
            with self.subTest(fields=tuple(override)):
                with self.assertRaises(ValueError):
                    make_payload(**self.arguments(**override))


if __name__ == "__main__":
    unittest.main()
