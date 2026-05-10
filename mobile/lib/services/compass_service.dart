import 'dart:async';
import 'compass_service_stub.dart'
    if (dart.library.io) 'compass_service_mobile.dart'
    if (dart.library.js_interop) 'compass_service_web.dart';

abstract class CompassService {
  static CompassService? _instance;
  static CompassService get instance => _instance ??= getCompassService();

  Stream<double?> get headingStream;
}
