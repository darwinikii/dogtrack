import 'package:flutter_compass/flutter_compass.dart';
import 'compass_service.dart';

class MobileCompassService implements CompassService {
  @override
  Stream<double?> get headingStream => 
      FlutterCompass.events?.map((event) => event.heading) ?? const Stream.empty();
}

CompassService getCompassService() => MobileCompassService();
