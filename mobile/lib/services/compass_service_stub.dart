import 'compass_service.dart';

class StubCompassService implements CompassService {
  @override
  Stream<double?> get headingStream => const Stream.empty();
}

CompassService getCompassService() => throw UnsupportedError('Cannot create a compass service');
