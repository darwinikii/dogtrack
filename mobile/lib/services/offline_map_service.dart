import 'package:flutter_map/flutter_map.dart';
import '../models/offline_region.dart';
import '../models/map_provider.dart';
import 'offline_map_service_stub.dart'
    if (dart.library.io) 'offline_map_service_mobile.dart'
    if (dart.library.js_interop) 'offline_map_service_web.dart';

abstract class OfflineMapService {
  static OfflineMapService? _instance;
  static OfflineMapService get instance => _instance ??= getOfflineMapService();

  Future<void> initialize();
  Future<List<OfflineRegion>> getSavedRegions();
  Future<void> downloadRegion({
    required String name,
    required LatLngBounds bounds,
    required MapProvider provider,
    int minZoom = 1,
    int maxZoom = 18,
    required void Function(double progress) onProgress,
    required void Function() onComplete,
    required void Function(Object error) onError,
  });
  Future<Map<int, int>> estimateTileCount({
    required LatLngBounds bounds,
    required MapProvider provider,
    int minZoom = 1,
    int maxZoom = 18,
  });
  Future<void> cancelDownload(String name);
  Future<void> deleteRegion(String name);
  bool get isSupported;
  TileProvider getTileProvider(List<String> storeNames);
  Future<bool> checkConnectivity();
}
