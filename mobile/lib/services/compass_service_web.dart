import 'dart:async';
import 'dart:js_interop';
import 'package:web/web.dart' as web;
import 'compass_service.dart';

class WebCompassService implements CompassService {
  final StreamController<double?> _controller = StreamController<double?>.broadcast();

  WebCompassService() {
    _init();
  }

  @override
  Stream<double?> get headingStream => _controller.stream;

  void _init() {
    web.window.addEventListener('deviceorientationabsolute', (web.Event event) {
      final orientation = event as web.DeviceOrientationEvent;
      if (orientation.alpha != null) {
        _controller.add(360 - orientation.alpha!);
      }
    }.toJS);

    web.window.addEventListener('deviceorientation', (web.Event event) {
      final orientation = event as web.DeviceOrientationEvent;
      if (orientation.alpha != null) {
        _controller.add(360 - orientation.alpha!);
      }
    }.toJS);
  }
}

CompassService getCompassService() => WebCompassService();
