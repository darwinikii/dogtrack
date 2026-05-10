import 'dart:convert';
import 'dart:math';
import 'dart:io';
import 'package:flutter/foundation.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:flutter_map_tile_caching/flutter_map_tile_caching.dart';
import 'package:latlong2/latlong.dart';
import 'package:shared_preferences/shared_preferences.dart';
import '../models/offline_region.dart';
import '../models/map_provider.dart';
import 'offline_map_service.dart';
import 'map_tile_manager_service.dart';

class MobileOfflineMapService implements OfflineMapService {
  static const String _regionsKey = "offline_regions_v1";

  @override
  bool get isSupported => true;

  @override
  Future<bool> checkConnectivity() async {
    try {
      final result = await InternetAddress.lookup('google.com').timeout(const Duration(seconds: 3));
      return result.isNotEmpty && result[0].rawAddress.isNotEmpty;
    } catch (_) {
      return false;
    }
  }

  @override
  Future<void> initialize() async {
    await FMTCObjectBoxBackend().initialise();
    await FMTCStore('mapStore').manage.create();
  }

  @override
  Future<List<OfflineRegion>> getSavedRegions() async {
    final prefs = await SharedPreferences.getInstance();
    final storedList = prefs.getStringList(_regionsKey) ?? [];

    final loadedRegions = <OfflineRegion>[];

    for (final storeName in storedList) {
      try {
        final store = FMTCStore(storeName);
        final metadata = await store.metadata.read;
        if (!metadata.containsKey('bounds')) continue;

        final boundsData = jsonDecode(metadata['bounds']!);
        final bounds = LatLngBounds(
          LatLng(boundsData['swLat'], boundsData['swLon']),
          LatLng(boundsData['neLat'], boundsData['neLon']),
        );

        MapProvider provider = MapProvider.osm;
        if (metadata.containsKey('provider')) {
          provider = MapProvider.values.firstWhere(
            (e) => e.name == metadata['provider'],
            orElse: () => MapProvider.osm,
          );
        }

        int minZoom = 1;
        if (metadata.containsKey('minZoom')) {
          minZoom = int.tryParse(metadata['minZoom']!) ?? 1;
        }
        int maxZoom = 18;
        if (metadata.containsKey('maxZoom')) {
          maxZoom = int.tryParse(metadata['maxZoom']!) ?? 18;
        }

        final stats = await store.stats.all;
        final size = _formatSize(stats.size);

        loadedRegions.add(
          OfflineRegion(
            name: storeName,
            bounds: bounds,
            size: size,
            provider: provider,
            minZoom: minZoom,
            maxZoom: maxZoom,
          ),
        );
      } catch (e) {
        debugPrint("Load saved region hata ($storeName): $e");
      }
    }
    return loadedRegions;
  }

  @override
  Future<void> downloadRegion({
    required String name,
    required LatLngBounds bounds,
    required MapProvider provider,
    int minZoom = 1,
    int maxZoom = 18,
    required void Function(double progress) onProgress,
    required void Function() onComplete,
    required void Function(Object error) onError,
  }) async {
    try {
      final store = FMTCStore(name);
      await store.manage.create();

      await store.metadata.setBulk(
        kvs: {
          'provider': provider.name,
          'minZoom': minZoom.toString(),
          'maxZoom': maxZoom.toString(),
          'bounds': jsonEncode({
            'swLat': bounds.southWest.latitude,
            'swLon': bounds.southWest.longitude,
            'neLat': bounds.northEast.latitude,
            'neLon': bounds.northEast.longitude,
          }),
        },
      );

      final (:downloadProgress, :tileEvents) = store.download.startForeground(
        region: RectangleRegion(bounds).toDownloadable(
          minZoom: minZoom,
          maxZoom: maxZoom,
          options: TileLayer(
            urlTemplate: provider.urlTemplate,
            subdomains: provider.subdomains,
            userAgentPackageName: MapTileManagerService.userAgent,
          ),
        ),
        parallelThreads: 5,
      );

      downloadProgress.listen(
        (event) {
          final progress = event.percentageProgress / 100;
          onProgress(progress);
        },
        onDone: () async {
          await _saveRegionToPrefs(name);
          onComplete();
        },
        onError: onError,
      );
    } catch (e) {
      onError(e);
    }
  }

  @override
  Future<Map<int, int>> estimateTileCount({
    required LatLngBounds bounds,
    required MapProvider provider,
    int minZoom = 1,
    int maxZoom = 18,
  }) async {
    final Map<int, int> counts = {};
    for (int z = minZoom; z <= maxZoom; z++) {
      final nw = _getTileCoords(bounds.northWest.latitude, bounds.northWest.longitude, z);
      final se = _getTileCoords(bounds.southEast.latitude, bounds.southEast.longitude, z);
      
      final int dx = (se.x - nw.x).abs() + 1;
      final int dy = (se.y - nw.y).abs() + 1;
      counts[z] = dx * dy;
    }
    return counts;
  }

  _Point _getTileCoords(double lat, double lon, int zoom) {
    final double latRad = lat * pi / 180;
    final int n = pow(2, zoom).toInt();
    final int xtile = ((lon + 180) / 360 * n).floor();
    final int ytile = ((1 - log(tan(latRad) + 1 / cos(latRad)) / pi) / 2 * n).floor();
    return _Point(xtile, ytile);
  }

  @override
  Future<void> cancelDownload(String name) async {
    final store = FMTCStore(name);
    await store.download.cancel();
    await store.manage.delete();
  }

  @override
  Future<void> deleteRegion(String name) async {
    final store = FMTCStore(name);
    await store.manage.delete();
    await _removeRegionFromPrefs(name);
  }

  @override
  TileProvider getTileProvider(List<String> storeNames) {
    final storesMap = <String, BrowseStoreStrategy>{};
    for (final name in storeNames) {
      storesMap[name] = BrowseStoreStrategy.readUpdateCreate;
    }
    storesMap['mapStore'] = BrowseStoreStrategy.readUpdateCreate;
    return FMTCTileProvider(stores: storesMap);
  }

  Future<void> _saveRegionToPrefs(String storeName) async {
    final prefs = await SharedPreferences.getInstance();
    final storedList = prefs.getStringList(_regionsKey) ?? [];

    if (!storedList.contains(storeName)) {
      storedList.add(storeName);
      await prefs.setStringList(_regionsKey, storedList);
    }
  }

  Future<void> _removeRegionFromPrefs(String storeName) async {
    final prefs = await SharedPreferences.getInstance();
    final storedList = prefs.getStringList(_regionsKey) ?? [];

    if (storedList.contains(storeName)) {
      storedList.remove(storeName);
      await prefs.setStringList(_regionsKey, storedList);
    }
  }

  String _formatSize(num bytes) {
    if (bytes <= 0) return "0 B";
    const suffixes = ["B", "KB", "MB", "GB", "TB"];
    var i = (log(bytes) / log(1024)).floor();
    i = i.clamp(0, suffixes.length - 1);
    return "${(bytes / pow(1024, i)).toStringAsFixed(2)} ${suffixes[i]}";
  }
}

class _Point {
  final int x;
  final int y;
  _Point(this.x, this.y);
}

OfflineMapService getOfflineMapService() => MobileOfflineMapService();
