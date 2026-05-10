import 'dart:async';
import 'dart:convert';
import 'dart:math' as math;
import 'dart:ui' as ui;
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:http/http.dart' as http;
import 'package:latlong2/latlong.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'package:web/web.dart' as web;
import '../models/offline_region.dart';
import '../models/map_provider.dart';
import 'offline_map_service.dart';
import 'map_tile_manager_service.dart';
import 'web_tile_db_service.dart';

class WebOfflineMapService implements OfflineMapService {
  static const String _regionsKey = "web_offline_regions_v1";

  @override
  bool get isSupported => true;

  @override
  Future<bool> checkConnectivity() async {
    return web.window.navigator.onLine;
  }

  @override
  Future<void> initialize() async {
  }

  @override
  Future<List<OfflineRegion>> getSavedRegions() async {
    final prefs = await SharedPreferences.getInstance();
    final storedData = prefs.getStringList(_regionsKey) ?? [];
    
    final List<OfflineRegion> regions = [];
    for (final jsonStr in storedData) {
      try {
        final data = jsonDecode(jsonStr);
        MapProvider provider = MapProvider.osm;
        if (data.containsKey('provider')) {
          provider = MapProvider.values.firstWhere(
            (e) => e.name == data['provider'],
            orElse: () => MapProvider.osm,
          );
        }
        
        int minZoom = 1;
        if (data.containsKey('minZoom')) {
          minZoom = data['minZoom'] ?? 1;
        }
        int maxZoom = 18;
        if (data.containsKey('maxZoom')) {
          maxZoom = data['maxZoom'] ?? 18;
        }

        regions.add(OfflineRegion(
          name: data['name'],
          bounds: LatLngBounds(
            LatLng(data['swLat'], data['swLon']),
            LatLng(data['neLat'], data['neLon']),
          ),
          size: data['size'] ?? "Bilinmiyor",
          provider: provider,
          minZoom: minZoom,
          maxZoom: maxZoom,
        ));
      } catch (e) {
        debugPrint("Web region decode error: $e");
      }
    }
    return regions;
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
      final List<({int z, int x, int y})> tiles = [];
      
      for (int z = minZoom; z <= maxZoom; z++) {
        final nw = _getTileCoords(bounds.northWest.latitude, bounds.northWest.longitude, z);
        final se = _getTileCoords(bounds.southEast.latitude, bounds.southEast.longitude, z);
        
        for (int x = nw.x; x <= se.x; x++) {
          for (int y = nw.y; y <= se.y; y++) {
            tiles.add((z: z, x: x, y: y));
          }
        }
      }

      if (tiles.isEmpty) {
        onComplete();
        return;
      }

      int downloaded = 0;
      int totalBytesDownloaded = 0;
      final total = tiles.length;
      
      const int batchSize = 10;
      for (int i = 0; i < tiles.length; i += batchSize) {
        final batch = tiles.skip(i).take(batchSize);
        await Future.wait(batch.map((tile) async {
          try {
            final subdomain = provider.subdomains[math.Random().nextInt(provider.subdomains.length)];
            final url = provider.urlTemplate
                .replaceFirst('{s}', subdomain)
                .replaceFirst('{z}', tile.z.toString())
                .replaceFirst('{x}', tile.x.toString())
                .replaceFirst('{y}', tile.y.toString());
            
            final response = await http.get(Uri.parse(url), headers: {
              'User-Agent': MapTileManagerService.userAgent,
            });

            if (response.statusCode == 200) {
              totalBytesDownloaded += response.bodyBytes.length;
              await WebTileDbService.saveTile(url, response.bodyBytes);
            }
          } catch (e) {
            debugPrint("Tile download error: $e");
          } finally {
            downloaded++;
            onProgress(downloaded / total);
          }
        }));
      }
      
      await _saveRegionMetadata(name, bounds, provider, totalBytesDownloaded, minZoom, maxZoom);
      
      onComplete();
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

  Future<void> _saveRegionMetadata(String name, LatLngBounds bounds, MapProvider provider, int bytes, int minZoom, int maxZoom) async {
    final prefs = await SharedPreferences.getInstance();
    final storedData = prefs.getStringList(_regionsKey) ?? [];
    
    storedData.removeWhere((jsonStr) => jsonDecode(jsonStr)['name'] == name);
    
    final newData = jsonEncode({
      'name': name,
      'swLat': bounds.southWest.latitude,
      'swLon': bounds.southWest.longitude,
      'neLat': bounds.northEast.latitude,
      'neLon': bounds.northEast.longitude,
      'provider': provider.name,
      'size': _formatSize(bytes),
      'minZoom': minZoom,
      'maxZoom': maxZoom,
    });
    
    storedData.add(newData);
    await prefs.setStringList(_regionsKey, storedData);
  }

  @override
  Future<void> cancelDownload(String name) async {
  }

  @override
  Future<void> deleteRegion(String name) async {
    final prefs = await SharedPreferences.getInstance();
    final storedData = prefs.getStringList(_regionsKey) ?? [];
    
    OfflineRegion? regionToDelete;
    for (final jsonStr in storedData) {
      final data = jsonDecode(jsonStr);
      if (data['name'] == name) {
        MapProvider provider = MapProvider.osm;
        if (data.containsKey('provider')) {
          provider = MapProvider.values.firstWhere(
            (e) => e.name == data['provider'],
            orElse: () => MapProvider.osm,
          );
        }
        regionToDelete = OfflineRegion(
          name: data['name'],
          bounds: LatLngBounds(
            LatLng(data['swLat'], data['swLon']),
            LatLng(data['neLat'], data['neLon']),
          ),
          size: data['size'] ?? "",
          provider: provider,
          minZoom: data['minZoom'] ?? 1,
          maxZoom: data['maxZoom'] ?? 16,
        );
        break;
      }
    }

    if (regionToDelete != null) {
      final minZoom = regionToDelete.minZoom;
      final maxZoom = regionToDelete.maxZoom;
      final bounds = regionToDelete.bounds;
      final provider = regionToDelete.provider;

      for (int z = minZoom; z <= maxZoom; z++) {
        final nw = _getTileCoords(bounds.northWest.latitude, bounds.northWest.longitude, z);
        final se = _getTileCoords(bounds.southEast.latitude, bounds.southEast.longitude, z);
        
        for (int x = nw.x; x <= se.x; x++) {
          for (int y = nw.y; y <= se.y; y++) {
            for (final subdomain in provider.subdomains) {
              final url = provider.urlTemplate
                  .replaceFirst('{s}', subdomain)
                  .replaceFirst('{z}', z.toString())
                  .replaceFirst('{x}', x.toString())
                  .replaceFirst('{y}', y.toString());
              
              WebTileDbService.deleteTile(url);
            }
          }
        }
      }
    }

    storedData.removeWhere((jsonStr) {
      try {
        return jsonDecode(jsonStr)['name'] == name;
      } catch (e) {
        return false;
      }
    });
    
    await prefs.setStringList(_regionsKey, storedData);
  }

  @override
  TileProvider getTileProvider(List<String> storeNames) {
    return WebDbTileProvider();
  }

  _Point _getTileCoords(double lat, double lon, int zoom) {
    final double latRad = lat * math.pi / 180;
    final int n = math.pow(2, zoom).toInt();
    final int xtile = ((lon + 180) / 360 * n).floor();
    final int ytile = ((1 - math.log(math.tan(latRad) + 1 / math.cos(latRad)) / math.pi) / 2 * n).floor();
    return _Point(xtile, ytile);
  }

  String _formatSize(int bytes) {
    if (bytes <= 0) return "0 B";
    const suffixes = ["B", "KB", "MB", "GB", "TB"];
    var i = (math.log(bytes) / math.log(1024)).floor();
    i = i.clamp(0, suffixes.length - 1);
    return "${(bytes / math.pow(1024, i)).toStringAsFixed(2)} ${suffixes[i]}";
  }
}

class WebDbTileProvider extends TileProvider {
  @override
  ImageProvider getImage(TileCoordinates coordinates, TileLayer options) {
    final url = getTileUrl(coordinates, options);
    return _WebDbImageProvider(url);
  }
}

class _WebDbImageProvider extends ImageProvider<String> {
  final String url;
  _WebDbImageProvider(this.url);

  @override
  Future<String> obtainKey(ImageConfiguration configuration) {
    return SynchronousFuture<String>(url);
  }

  @override
  ImageStreamCompleter loadImage(String key, ImageDecoderCallback decode) {
    final StreamController<ImageChunkEvent> chunkEvents = StreamController<ImageChunkEvent>();

    return MultiFrameImageStreamCompleter(
      codec: _loadAsync(key, decode, chunkEvents),
      scale: 1.0,
      chunkEvents: chunkEvents.stream,
      debugLabel: key,
    );
  }

  Future<ui.Codec> _loadAsync(
    String key,
    ImageDecoderCallback decode,
    StreamController<ImageChunkEvent> chunkEvents,
  ) async {
    try {
      final bytes = await WebTileDbService.getTile(url);
      if (bytes != null) {
        final ui.ImmutableBuffer buffer = await ui.ImmutableBuffer.fromUint8List(bytes);
        return decode(buffer);
      }

      final response = await http.get(Uri.parse(url));
      if (response.statusCode == 200) {
        await WebTileDbService.saveTile(url, response.bodyBytes);
        final ui.ImmutableBuffer buffer = await ui.ImmutableBuffer.fromUint8List(response.bodyBytes);
        return decode(buffer);
      }
    } catch (e) {
      debugPrint("WebDbImageProvider load error: $e");
    }
    
    throw Exception('Tile yüklenemedi: $url');
  }
}

class _Point {
  final int x;
  final int y;
  _Point(this.x, this.y);
}

OfflineMapService getOfflineMapService() => WebOfflineMapService();
