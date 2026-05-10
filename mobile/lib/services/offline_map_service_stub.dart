import 'offline_map_service.dart';

abstract class StubOfflineMapService implements OfflineMapService {
  @override
  Future<bool> checkConnectivity() async => true;
}

OfflineMapService getOfflineMapService() => throw UnsupportedError('Cannot create an offline map service');
