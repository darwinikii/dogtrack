import 'dart:typed_data';

class LoraConstants {
  static const int magicValue = 0xCA;
  static const int bleHeaderSize = 5;
  static const int bleDescriptorHeaderSize = 9;
}

enum PacketType {
  none(0x00),
  ping(0x01),
  pong(0x02),
  ack(0x03),
  debugString(0x04),
  error(0x05),
  gpsFull(0x10),
  gpsPart(0x11),
  gpsEvent(0x12),
  motionState(0x20),
  imuEvent(0x21),
  imuRaw(0x22),
  powerStatus(0x30),
  powerEvent(0x31),
  rfStatus(0x40),
  rfEvent(0x41),
  sysStatus(0x50),
  sysEvent(0x51);

  final int value;
  const PacketType(this.value);
  static PacketType fromInt(int value) => PacketType.values.firstWhere(
    (e) => e.value == value,
    orElse: () => PacketType.none,
  );
}

enum PacketPriority {
  immediate(0),
  critical(1),
  high(2),
  normal(3),
  low(4);

  final int value;
  const PacketPriority(this.value);
}

class PacketFlags {
  final int value;
  PacketFlags(this.value);
  bool get isAckRequired => (value & 0x01) != 0;
}

class LoraPacketHeader {
  final PacketType type;
  final int sequence;
  final PacketFlags flags;
  final int rssi;

  LoraPacketHeader({
    required this.type,
    required this.sequence,
    required this.flags,
    required this.rssi,
  });

  factory LoraPacketHeader.fromByteData(ByteData data) {
    return LoraPacketHeader(
      type: PacketType.fromInt(data.getUint8(0)),
      sequence: data.getUint16(
        1,
        Endian.little,
      ),
      flags: PacketFlags(data.getUint8(3)),
      rssi: data.getInt8(4),
    );
  }
}

class BlePacketDescriptor {
  final PacketType type;
  final PacketPriority priority;
  final int timestamp;
  final bool mergeable;
  final int flags;
  final Uint8List payload;

  BlePacketDescriptor({
    required this.type,
    this.priority = PacketPriority.normal,
    int? timestamp,
    this.mergeable = true,
    this.flags = 0,
    required this.payload,
  }) : timestamp = timestamp ?? DateTime.now().millisecondsSinceEpoch ~/ 1000;

  Uint8List toBytes() {
    final buffer = Uint8List(
      LoraConstants.bleDescriptorHeaderSize + payload.length,
    );
    final bd = ByteData.view(buffer.buffer);
    bd.setUint8(0, type.value);
    bd.setUint8(1, priority.value);
    bd.setUint32(2, timestamp, Endian.little);
    bd.setUint8(6, mergeable ? 1 : 0);
    bd.setUint8(7, flags);
    bd.setUint8(8, payload.length);
    buffer.setRange(9, buffer.length, payload);
    return buffer;
  }
}

class GpsFullData {
  final double lat, lon, alt, speed;
  final int heading, sats, hdop;

  GpsFullData({
    required this.lat,
    required this.lon,
    required this.alt,
    required this.speed,
    required this.heading,
    required this.sats,
    required this.hdop,
  });

  factory GpsFullData.fromByteData(ByteData data, int offset) {
    return GpsFullData(
      lat: data.getInt32(offset, Endian.little) / 1e7,
      lon: data.getInt32(offset + 4, Endian.little) / 1e7,
      alt: data.getInt32(offset + 8, Endian.little) / 100.0,
      speed: data.getUint16(offset + 12, Endian.little) / 100.0,
      heading: data.getUint16(offset + 14, Endian.little),
      sats: data.getUint8(offset + 16),
      hdop: data.getUint8(offset + 17),
    );
  }
}

class GpsPartData {
  final int mask;
  final double lat, lon, alt, speed;
  final int heading, sats, fixType, hdop;

  GpsPartData({
    required this.mask,
    required this.lat,
    required this.lon,
    required this.alt,
    required this.speed,
    required this.heading,
    required this.sats,
    required this.fixType,
    required this.hdop,
  });

  factory GpsPartData.fromByteData(ByteData data, int offset) {
    return GpsPartData(
      mask: data.getUint8(offset),
      lat: data.getInt32(offset + 1, Endian.little) / 1e7,
      lon: data.getInt32(offset + 5, Endian.little) / 1e7,
      alt: data.getInt32(offset + 9, Endian.little) / 100.0,
      speed: data.getUint16(offset + 13, Endian.little) / 100.0,
      heading: data.getUint16(offset + 15, Endian.little),
      sats: data.getUint8(offset + 17),
      fixType: data.getUint8(offset + 18),
      hdop: data.getUint8(offset + 19),
    );
  }
}

class PowerStatusData {
  final int vbat;
  final int? event;

  PowerStatusData({required this.vbat, this.event});

  factory PowerStatusData.fromByteData(
    ByteData data,
    int offset, {
    bool hasEvent = false,
  }) {
    return PowerStatusData(
      event: hasEvent ? data.getUint8(offset) : null,
      vbat: data.getUint16(hasEvent ? offset + 1 : offset, Endian.little),
    );
  }

  double get batteryPercentage {
    const minVoltage = 3300; // 3.3V
    const maxVoltage = 4200; // 4.2V
    return ((vbat.clamp(minVoltage, maxVoltage) - minVoltage) /
            (maxVoltage - minVoltage)) *
        100;
  }
}

class SysStatusData {
  final int uptime, temp, resetReason;
  SysStatusData({
    required this.uptime,
    required this.temp,
    required this.resetReason,
  });
  factory SysStatusData.fromByteData(ByteData data, int offset) {
    return SysStatusData(
      uptime: data.getUint32(offset, Endian.little),
      temp: data.getInt8(offset + 4),
      resetReason: data.getUint8(offset + 5),
    );
  }
}

class RfStatusData {
  final int rssi, snr, retryCount;
  RfStatusData({
    required this.rssi,
    required this.snr,
    required this.retryCount,
  });
  factory RfStatusData.fromByteData(ByteData data, int offset) {
    return RfStatusData(
      rssi: data.getInt8(offset),
      snr: data.getInt8(offset + 1),
      retryCount: data.getUint16(offset + 2, Endian.little),
    );
  }
}
