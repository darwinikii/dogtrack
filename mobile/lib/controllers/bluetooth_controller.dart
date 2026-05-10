import 'dart:async';
import 'package:flutter/foundation.dart' show kIsWeb, debugPrint;
import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:latlong2/latlong.dart';
import '../models/lora_packet.dart';
import 'dart:io' show Platform;
import '../services/packet_parser.dart';

class BluetoothController extends ChangeNotifier {
  static const String serviceUuid = "d0612ace-0000-1000-8000-00805f9b34fb";
  static const String notifyUuid = "d0612ace-0001-1000-8000-00805f9b34fb";
  static const String writeUuid = "d0612ace-0002-1000-8000-00805f9b34fb";

  BluetoothDevice? _device;
  BluetoothCharacteristic? _notifyChar;
  BluetoothCharacteristic? _writeChar;
  StreamSubscription? _notifySub;
  StreamSubscription? _lastValueSub;

  bool _isConnected = false;
  bool get isConnected => _isConnected;

  bool _isMockConnection = false;
  bool get isMockConnection => _isMockConnection;
  Timer? _mockTimer;

  bool _isManuallyDisconnected = false;
  Timer? _reconnectTimer;

  String _status = "Bağlantı Yok";
  String get status => _status;

  List<ScanResult> _scanResults = [];
  List<ScanResult> get scanResults => _scanResults;

  bool _isScanning = false;
  bool get isScanning => _isScanning;

  final List<String> _logs = [];
  List<String> get logs => _logs;

  void _log(String msg) {
    String time = DateTime.now().toString().split(' ').last.substring(0, 8);
    _logs.insert(0, "[$time] $msg");
    if (_logs.length > 50) _logs.removeLast();
    debugPrint(msg);
    notifyListeners();
  }

  void clearLogs() {
    _logs.clear();
    notifyListeners();
  }

  GpsFullData? _dogGps;
  GpsFullData? get dogGps => _dogGps;

  PowerStatusData? _powerStatus;
  PowerStatusData? get powerStatus => _powerStatus;

  SysStatusData? _sysStatus;
  SysStatusData? get sysStatus => _sysStatus;

  RfStatusData? _rfStatus;
  RfStatusData? get rfStatus => _rfStatus;

  int? _lastRtt;
  int? get lastRtt => _lastRtt;

  String? _motionState;
  String? get motionState => _motionState;

  Future<void> startScan() async {
    if (_isScanning) return;

    _log("Tarama başlatılıyor...");
    _scanResults.clear();
    notifyListeners();

    if (!kIsWeb) {
      if (await Permission.bluetoothScan.request().isDenied ||
          await Permission.bluetoothConnect.request().isDenied ||
          await Permission.location.request().isDenied) {
        _log("HATA: İzinler reddedildi!");
        _status = "İzin Reddedildi";
        notifyListeners();
        return;
      }
    }

    _isScanning = true;
    notifyListeners();

    var subscription = FlutterBluePlus.onScanResults.listen((results) {
      if (!kIsWeb) {
        _scanResults = results;
        notifyListeners();
      }
    });

    try {
      final targetService = Guid.fromString(serviceUuid);

      await FlutterBluePlus.startScan(
        timeout: const Duration(seconds: 15),
        withServices: [], 
        webOptionalServices: [targetService],
      );

      if (kIsWeb) {
        final systemDevices = await FlutterBluePlus.systemDevices([]);
        if (systemDevices.isNotEmpty) {
          _scanResults = systemDevices.map((d) => ScanResult(
            device: d,
            advertisementData: AdvertisementData(
              advName: d.platformName,
              txPowerLevel: null,
              connectable: true,
              appearance: null,
              serviceUuids: [targetService],
              serviceData: {},
              manufacturerData: {},
            ),
            rssi: -50,
            timeStamp: DateTime.now(),
          )).toList();
          _log("Web: ${systemDevices.length} cihaz hazır.");
          notifyListeners();
        }
      }
    } catch (e) {
      _log("Tarama Hatası: $e");
    }

    if (!kIsWeb) {
      await FlutterBluePlus.isScanning.where((val) => val == false).first;
    }
    
    _isScanning = false;
    await subscription.cancel();
    notifyListeners();
    _log("Tarama bitti.");
  }

  Future<void> stopScan() async {
    await FlutterBluePlus.stopScan();
    _isScanning = false;
    notifyListeners();
  }

  Future<void> connectToDevice(BluetoothDevice device) async {
    _log("Cihaza bağlanılıyor: ${device.platformName}");
    _status = "Bağlanıyor...";
    _device = device;
    _isManuallyDisconnected = false;
    _reconnectTimer?.cancel();
    notifyListeners();

    try {
      await _device!.connect(
        license: License.free,
        timeout: const Duration(seconds: 10),
      );

      if (!kIsWeb && Platform.isAndroid) {
        try {
          _log("MTU ayarlanıyor...");
          await _device!.requestMtu(223);
        } catch (e) {
          _log("MTU Hatası: $e");
        }
      }

      _isConnected = true;
      _status = "Servisler Aranıyor...";
      notifyListeners();

      List<BluetoothService> services = await _device!.discoverServices();
      _log("--- Servis Keşfi Başladı ---");
      for (var service in services) {
        String sUuid = service.uuid.toString().toLowerCase();
        _log("Servis: $sUuid");

        if (sUuid == serviceUuid || sUuid.contains("d0612ace")) {
          _log(">> ANA SERVİS BULUNDU!");
          for (var char in service.characteristics) {
            String cUuid = char.uuid.toString().toLowerCase();
            _log(
              "   Char: $cUuid | Prop: notify=${char.properties.notify}, write=${char.properties.write}",
            );

            if (cUuid.contains("0001") || cUuid.contains("d0612ace-0001")) {
              _notifyChar = char;
              _log("   [EŞLEŞTİ] Notify Karakteristiği");
            } else if (cUuid.contains("0002") ||
                cUuid.contains("d0612ace-0002")) {
              _writeChar = char;
              _log("   [EŞLEŞTİ] Write Karakteristiği");
            }
          }
        }
      }
      _log("--- Servis Keşfi Bitti ---");

      if (kIsWeb) {
        _log("Web için hazırlık gecikmesi (1s)...");
        await Future.delayed(const Duration(seconds: 1));
      }

      if (_notifyChar != null) {
        if (!kIsWeb) {
          try {
            _log("Bildirimler (Notify) açılıyor...");
            await _notifyChar!
                .setNotifyValue(true)
                .timeout(
                  const Duration(seconds: 5),
                  onTimeout: () {
                    _log("UYARI: setNotifyValue zaman aşımına uğradı...");
                    return false;
                  },
                );
          } catch (e) {
            _log("setNotifyValue Hatası: $e");
          }
        }

        _notifySub?.cancel();
        _notifySub = _notifyChar!.onValueReceived.listen((data) {
          _handleData(data);
        });

        _lastValueSub?.cancel();
        _lastValueSub = _notifyChar!.lastValueStream.listen((data) {
          if (data.isNotEmpty) {
            _handleData(data);
          }
        });
      }

      _status = "Bağlandı";
      _device!.connectionState.listen((state) {
        if (state == BluetoothConnectionState.disconnected) {
          if (!_isManuallyDisconnected) {
            _log("Bağlantı beklenmedik şekilde koptu, tekrar denenecek...");
            _status = "Yeniden Bağlanıyor...";
            _startReconnectionTimer();
          } else {
            _log("Bağlantı kullanıcı tarafından kesildi.");
          }
          _onDisconnected();
        }
      });
      notifyListeners();
    } catch (e) {
      _log("BAĞLANTI HATASI: $e");
      _status = "Hata: $e";
      notifyListeners();
    }
  }

  Future<void> connectToMockDevice({LatLng? startPos}) async {
    _log("Test cihazına (Simülasyon) bağlanılıyor...");
    _status = "Bağlanıyor...";
    _isManuallyDisconnected = false;
    _reconnectTimer?.cancel();
    notifyListeners();

    await Future.delayed(const Duration(seconds: 1));

    _isConnected = true;
    _isMockConnection = true;
    _status = "Bağlandı (Sim)";
    _log("Test cihazı bağlandı. Veri üretiliyor...");

    double lat = startPos?.latitude ?? 39.9334;
    double lon = startPos?.longitude ?? 32.8597;

    lat += 0.001;
    lon += 0.001;

    _mockTimer?.cancel();
    _mockTimer = Timer.periodic(const Duration(seconds: 2), (timer) {
      lat += (DateTime.now().millisecond % 10 - 5) / 50000;
      lon += (DateTime.now().microsecond % 10 - 5) / 50000;

      int vbat = 4200 - (timer.tick % 900);

      _dogGps = GpsFullData(
        lat: lat,
        lon: lon,
        alt: 450.5,
        speed: 5.2,
        heading: 120,
        sats: 12,
        hdop: 1,
      );
      _powerStatus = PowerStatusData(vbat: vbat);
      _sysStatus = SysStatusData(
        uptime: timer.tick * 2,
        temp: 35,
        resetReason: 1,
      );
      _rfStatus = RfStatusData(rssi: -65, snr: 8, retryCount: 0);
      _motionState = "Hareketli";
      _lastRtt = 45;

      _log("Mock Veri: GPS=$lat, $lon | VBat=${vbat}mV");
      notifyListeners();
    });

    notifyListeners();
  }

  Future<void> connect() async {
    await startScan();
    for (var r in _scanResults) {
      if (r.device.platformName.startsWith("ESP32")) {
        await connectToDevice(r.device);
        break;
      }
    }
  }

  Future<void> disconnect() async {
    _isManuallyDisconnected = true;
    _reconnectTimer?.cancel();
    _mockTimer?.cancel();

    if (_isMockConnection) {
      _log("Simülasyon durduruluyor...");
      _onDisconnected();
    } else if (_device != null) {
      _log("Bağlantı kesiliyor...");
      await _device!.disconnect();
      _onDisconnected();
    }
  }

  void _onDisconnected() {
    _isConnected = false;
    _isMockConnection = false;
    if (_isManuallyDisconnected) {
      _status = "Bağlantı Yok";
    } else {
      _status = "Bağlantı Koptu";
    }
    _notifySub?.cancel();
    _lastValueSub?.cancel();
    _notifyChar = null;
    _writeChar = null;
    notifyListeners();
  }

  void _startReconnectionTimer() {
    _reconnectTimer?.cancel();
    _reconnectTimer = Timer(const Duration(seconds: 5), () {
      if (!_isConnected && !_isManuallyDisconnected && _device != null) {
        _log("Otomatik yeniden bağlanma deneniyor...");
        connectToDevice(_device!);
      }
    });
  }

  void _handleData(List<int> data) {
    final result = PacketParser.parse(data);
    if (result == null) return;

    _log("Paket: T=${result.type.name}, RSSI=${result.rssi}");

    if (result is GpsResult) {
      _dogGps = result.data;
    } else if (result is GpsPartResult) {
      _dogGps = GpsFullData(
        lat: result.data.lat,
        lon: result.data.lon,
        alt: result.data.alt,
        speed: result.data.speed,
        heading: result.data.heading,
        sats: result.data.sats,
        hdop: result.data.hdop,
      );
    } else if (result is PowerResult) {
      _powerStatus = result.data;
    } else if (result is SysStatusResult) {
      _sysStatus = result.data;
    } else if (result is RfStatusResult) {
      _rfStatus = result.data;
    } else if (result is MotionResult) {
      _motionState = result.state;
    } else if (result is PongResult) {
      _lastRtt = result.rtt;
      _log("RTT: $_lastRtt ms");
    }

    notifyListeners();
  }

  Future<void> sendPing() async {
    if (_writeChar == null) {
      _log("HATA: Yazma kanalı yok!");
      return;
    }

    _log("Ping gönderiliyor...");
    final packet = PacketBuilder.buildPing();

    try {
      await _writeChar!.write(packet, withoutResponse: false);
      _log("Ping yazıldı.");
    } catch (e) {
      _log("Yazma Hatası: $e");
    }
  }

  @override
  void dispose() {
    _reconnectTimer?.cancel();
    _mockTimer?.cancel();
    _notifySub?.cancel();
    _lastValueSub?.cancel();
    super.dispose();
  }
}
