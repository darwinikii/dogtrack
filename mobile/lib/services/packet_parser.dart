import 'dart:typed_data';
import 'package:flutter/foundation.dart' show debugPrint;
import '../models/lora_packet.dart';

abstract class PacketResult {
  final PacketType type;
  final int sequence, rssi;
  PacketResult({
    required this.type,
    required this.sequence,
    required this.rssi,
  });
}

class GpsResult extends PacketResult {
  final GpsFullData data;
  GpsResult(
    this.data, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class GpsPartResult extends PacketResult {
  final GpsPartData data;
  GpsPartResult(
    this.data, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class PowerResult extends PacketResult {
  final PowerStatusData data;
  PowerResult(
    this.data, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class SysStatusResult extends PacketResult {
  final SysStatusData data;
  SysStatusResult(
    this.data, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class MotionResult extends PacketResult {
  final String state;
  MotionResult(
    this.state, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class PongResult extends PacketResult {
  final int rtt;
  PongResult(
    this.rtt, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class RfStatusResult extends PacketResult {
  final RfStatusData data;
  RfStatusResult(
    this.data, {
    required super.type,
    required super.sequence,
    required super.rssi,
  });
}

class PacketParser {
  static PacketResult? parse(List<int> rawData) {
    if (rawData.length < LoraConstants.bleHeaderSize) return null;
    try {
      final bd = ByteData.sublistView(Uint8List.fromList(rawData));
      final header = LoraPacketHeader.fromByteData(bd);
      const int offset = LoraConstants.bleHeaderSize;

      switch (header.type) {
        case PacketType.gpsFull:
          if (rawData.length < offset + 18) return null;
          return GpsResult(
            GpsFullData.fromByteData(bd, offset),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        case PacketType.gpsPart:
          if (rawData.length < offset + 20) return null;
          return GpsPartResult(
            GpsPartData.fromByteData(bd, offset),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        case PacketType.powerStatus:
        case PacketType.powerEvent:
          bool hasEvent = header.type == PacketType.powerEvent;
          if (rawData.length < offset + (hasEvent ? 3 : 2)) return null;
          return PowerResult(
            PowerStatusData.fromByteData(bd, offset, hasEvent: hasEvent),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        case PacketType.sysStatus:
          if (rawData.length < offset + 6) return null;
          return SysStatusResult(
            SysStatusData.fromByteData(bd, offset),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        case PacketType.rfStatus:
          if (rawData.length < offset + 4) return null;
          return RfStatusResult(
            RfStatusData.fromByteData(bd, offset),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        case PacketType.motionState:
          if (rawData.length < offset + 1) return null;
          return MotionResult(
            _parseMotionState(bd.getUint8(offset)),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        case PacketType.pong:
          if (rawData.length < offset + 6) return null;
          return PongResult(
            _calculateRtt(bd, offset),
            type: header.type,
            sequence: header.sequence,
            rssi: header.rssi,
          );
        default:
          return null;
      }
    } catch (e) {
      debugPrint("PacketParser Error: $e");
      return null;
    }
  }

  static String _parseMotionState(int value) {
    const states = ["Bilinmiyor", "Duruyor", "Yürüyor", "Koşuyor", "Ferma"];
    return (value < states.length) ? states[value] : states[0];
  }

  static int _calculateRtt(ByteData bd, int offset) {
    int t1 = bd.getUint32(offset, Endian.little);
    int internalDelayB = bd.getUint16(offset + 4, Endian.little);
    int t4 = DateTime.now().millisecondsSinceEpoch % 4294967296;
    return ((t4 - t1) % 4294967296) - internalDelayB;
  }
}

class PacketBuilder {
  static Uint8List buildPing() {
    final payload = Uint8List(4);
    ByteData.view(payload.buffer).setUint32(
      0,
      DateTime.now().millisecondsSinceEpoch % 4294967296,
      Endian.little,
    );
    return BlePacketDescriptor(
      type: PacketType.ping,
      priority: PacketPriority.immediate,
      payload: payload,
    ).toBytes();
  }
}
