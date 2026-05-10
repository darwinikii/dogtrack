import 'dart:typed_data';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_dogtrack_ui/models/lora_packet.dart';
import 'package:esp32_dogtrack_ui/services/packet_parser.dart';

void main() {
  group('BLE PacketParser Tests (ESP32 -> App)', () {
    test('Should parse GPS_FULL packet correctly (No Magic)', () {
      // BLE Header: Type (0x10), Seq (0x0001), Flags (0x01), RSSI (-65 / 0xBF)
      final header = [0x10, 0x01, 0x00, 0x01, 0xBF];

      final payload = Uint8List(18);
      final bd = ByteData.view(payload.buffer);
      bd.setInt32(0, 400000000, Endian.little); // 40.0 lat
      bd.setInt32(4, 320000000, Endian.little); // 32.0 lon
      bd.setInt32(8, 50000, Endian.little);
      bd.setUint16(12, 1234, Endian.little);
      bd.setUint16(14, 180, Endian.little);
      bd.setUint8(16, 12);
      bd.setUint8(17, 1);

      final rawPacket = [...header, ...payload];

      final result = PacketParser.parse(rawPacket);

      expect(result, isNotNull);
      expect(result!.type, PacketType.gpsFull);
      expect(result.sequence, 1);
      expect(result.rssi, -65);
    });
  });

  group('BLE PacketBuilder Tests (App -> ESP32)', () {
    test('Should build Ping packet in BlePacketDescriptor format', () {
      final packet = PacketBuilder.buildPing();

      // Header: Type(1), Pri(1), TS(4), Merge(1), Flags(1), Len(1) = 9 bytes
      // Payload: TS(4)
      expect(packet.length, 9 + 4);
      expect(packet[0], 0x01); // Type Ping
      expect(packet[1], 3); // Default Priority (Normal = 3)
      expect(packet[6], 1); // Mergeable = true
      expect(packet[8], 4); // Payload Len = 4
    });
  });
}
