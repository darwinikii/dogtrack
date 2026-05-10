import 'package:flutter_map/flutter_map.dart';
import 'map_provider.dart';

class OfflineRegion {
  final String name;
  final LatLngBounds bounds;
  final String size;
  final MapProvider provider;
  final int minZoom;
  final int maxZoom;
  final bool isDownloading;
  final double progress;

  OfflineRegion({
    required this.name,
    required this.bounds,
    required this.size,
    this.provider = MapProvider.osm,
    this.minZoom = 1,
    this.maxZoom = 18,
    this.isDownloading = false,
    this.progress = 0.0,
  });

  OfflineRegion copyWith({
    String? name,
    LatLngBounds? bounds,
    String? size,
    MapProvider? provider,
    int? minZoom,
    int? maxZoom,
    bool? isDownloading,
    double? progress,
  }) {
    return OfflineRegion(
      name: name ?? this.name,
      bounds: bounds ?? this.bounds,
      size: size ?? this.size,
      provider: provider ?? this.provider,
      minZoom: minZoom ?? this.minZoom,
      maxZoom: maxZoom ?? this.maxZoom,
      isDownloading: isDownloading ?? this.isDownloading,
      progress: progress ?? this.progress,
    );
  }
}
